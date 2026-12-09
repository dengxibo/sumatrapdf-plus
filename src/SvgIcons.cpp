/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: Simplified BSD (see COPYING.BSD) */

#include "utils/BaseUtil.h"
#include "SvgIcons.h"

// https://github.com/tabler/tabler-icons/blob/master/icons/folder.svg
static const char* gIconFileOpen =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.75" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M5 4h4l3 3h7a2 2 0 0 1 2 2v8a2 2 0 0 1 -2 2h-14a2 2 0 0 1 -2 -2v-11a2 2 0 0 1 2 -2" />
</svg>)";

// https://github.com/tabler/tabler-icons/blob/master/icons/printer.svg
static const char* gIconPrint =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.75" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M17 17h2a2 2 0 0 0 2 -2v-4a2 2 0 0 0 -2 -2h-14a2 2 0 0 0 -2 2v4a2 2 0 0 0 2 2h2" />
  <path d="M17 9v-4a2 2 0 0 0 -2 -2h-6a2 2 0 0 0 -2 2v4" />
  <rect x="7" y="13" width="10" height="8" rx="2" />
</svg>)";

// https://github.com/tabler/tabler-icons/blob/master/icons/arrow-left.svg
static const char* gIconPagePrev =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.9" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <line x1="5" y1="12" x2="19" y2="12" />
  <line x1="5" y1="12" x2="11" y2="18" />
  <line x1="5" y1="12" x2="11" y2="6" />
</svg>)";

// https://github.com/tabler/tabler-icons/blob/master/icons/arrow-right.svg
static const char* gIconPageNext =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.9" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <line x1="5" y1="12" x2="19" y2="12" />
  <line x1="13" y1="18" x2="19" y2="12" />
  <line x1="13" y1="6" x2="19" y2="12" />
</svg>)";

// https://github.com/tabler/tabler-icons/blob/master/icons/layout-rows.svg
static const char* gIconLayoutContinuous =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.9" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <rect x="3" y="3" width="18" height="18" rx="2" />
  <line x1="3" y1="12" x2="21" y2="12" />
</svg>)";

// Portrait rounded rect: Fit Single Page vs AnnotSquare (square).
static const char* gIconLayoutSinglePage =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <rect x="5" y="3" width="14" height="18" rx="2" />
</svg>)";

// Rounded split-page outline, scaled and thinned to match the toolbar icons.
// The full-canvas rect gets the theme background during toolbar rasterization,
// keeping antialiased edges from blending against white in dark themes.
static const char* gIconLayoutFacing =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.9" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <rect x="3" y="3" width="18" height="18" rx="2" />
  <line x1="12" y1="3" x2="12" y2="21" />
</svg>)";

// Frame matches LayoutFacing. One centered dashed rule.
static const char* gIconPdfSplitView =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.9" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <rect x="3" y="3" width="18" height="18" rx="2" />
  <path stroke-width="1.35" stroke-linecap="butt" d="M12 3V5.4M12 6.9V9.3M12 10.8V13.2M12 14.7V17.1M12 18.6V21"/>
</svg>)";

static const char* gIconStackedSplitView =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.9" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <rect x="3" y="3" width="18" height="18" rx="2" />
  <path stroke-width="1.35" stroke-linecap="butt" d="M3 12H5.4M6.9 12H9.3M10.8 12H13.2M14.7 12H17.1M18.6 12H21"/>
</svg>)";

// https://github.com/tabler/tabler-icons/blob/master/icons/chevron-left.svg
static const char* gIconSearchPrev =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <polyline points="15 6 9 12 15 18" />
</svg>)";

// https://github.com/tabler/tabler-icons/blob/master/icons/chevron-right.svg
static const char* gIconSearchNext =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <polyline points="9 6 15 12 9 18" />
</svg>)";

// https://github.com/tabler/tabler-icons/blob/master/icons/letter-case.svg
static const char* gIconMatchCase =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <path stroke="none" d="M0 0h24v24H0z"/>
  <circle cx="18" cy="16" r="3" />
  <line x1="21" y1="13" x2="21" y2="19" />
  <path d="M3 19l5 -13l5 13" />
  <line x1="5" y1="14" x2="11" y2="14" />
</svg>)";

// "match whole word": lowercase "ab" over an underline bracketed at both ends,
// suggesting a complete word delimited by word boundaries (like VS Code's
// whole-word toggle). Custom icon drawn in the tabler stroke style.
static const char* gIconMatchWholeWord =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <path stroke="none" d="M0 0h24v24H0z"/>
  <circle cx="7" cy="11" r="2.5" />
  <line x1="9.5" y1="8.5" x2="9.5" y2="13.5" />
  <line x1="14.5" y1="6" x2="14.5" y2="13.5" />
  <circle cx="17" cy="11" r="2.5" />
  <path d="M3 16v3h18v-3" />
</svg>)";

// BM25 monogram: B on the left, 25 above m on the right. Keep the reference
// composition but use the adjacent search toggles' fine rounded stroke.
static const char* gIconRelatedSearch =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <path stroke="none" d="M0 0h24v24H0z"/>
  <path d="M3 19V5h3.5a3.5 3.5 0 0 1 0 7H3m3.5 0H7a3.5 3.5 0 0 1 0 7H3" />
  <path stroke-width="0.9" d="M12.5 6.5c0-2.5 4-2.5 4 0c0 1.5-4 3-4 4h4M21 5h-3v2.7c4-1.5 4 4.5-.5 2.8" />
  <path d="M12.5 19v-3.5a2.1 2.1 0 0 1 4.2 0V19m0-3.5a2.1 2.1 0 0 1 4.2 0V19" />
</svg>)";

// https://github.com/tabler/tabler-icons/blob/master/icons/zoom-in.svg
static const char* gIconZoomIn =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.9" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <circle cx="10" cy="10" r="7" />
  <line x1="7" y1="10" x2="13" y2="10" />
  <line x1="10" y1="7" x2="10" y2="13" />
  <line x1="21" y1="21" x2="15" y2="15" />
</svg>)";

// https://github.com/tabler/tabler-icons/blob/master/icons/zoom-out.svg
static const char* gIconZoomOut =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.9" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <circle cx="10" cy="10" r="7" />
  <line x1="7" y1="10" x2="13" y2="10" />
  <line x1="21" y1="21" x2="15" y2="15" />
</svg>)";

// https://github.com/tabler/tabler-icons/blob/master/icons/floppy-disk.svg
static const char* gIconSave =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <path stroke="none" d="M0 0h24v24H0z"/>
  <path d="M18 20h-12a2 2 0 0 1 -2 -2v-12a2 2 0 0 1 2 -2h9l5 5v9a2 2 0 0 1 -2 2" />
  <circle cx="12" cy="13" r="2" />
  <polyline points="4 8 10 8 10 4" />
</svg>)";

// sidebar toggle icon - custom
static const char* gIconBookmark =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.9" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <path stroke="none" d="M0 0h24v24H0z" fill="none"/>
  <rect x="3" y="4" width="18" height="16" rx="2" />
  <path d="M8 4v16" />
</svg>)";

// https://github.com/tabler/tabler-icons/blob/master/icons/rotate-2.svg - modified
static const char* gIconRotateLeft =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.9" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <path stroke="none" d="M0 0h24v24H0z" fill="none"/>
  <path d="M15 4.55a8 8 0 0 0 -6 14.9m0 -5.45v6h-6"/>
  <circle cx="18.37" cy="7.16" r="0.6" stroke="none" fill="currentColor"/>
  <circle cx="13" cy="19.94" r="0.6" stroke="none" fill="currentColor"/>
  <circle cx="16.84" cy="18.37" r="0.6" stroke="none" fill="currentColor"/>
  <circle cx="19.37" cy="15.1" r="0.6" stroke="none" fill="currentColor"/>
  <circle cx="19.94" cy="11" r="0.6" stroke="none" fill="currentColor"/>
</svg>)";

// The right-turn icon rotated another quarter turn around the same center.
static const char* gIconRotate180 =
    R"SVG(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.9" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <g transform="rotate(90 12 12)">
    <path d="M9 4.55a8 8 0 0 1 6 14.9m0 -5.45v6h6"/>
    <circle cx="5.63" cy="7.16" r="0.6" stroke="none" fill="currentColor"/>
    <circle cx="4.06" cy="11" r="0.6" stroke="none" fill="currentColor"/>
    <circle cx="4.63" cy="15.1" r="0.6" stroke="none" fill="currentColor"/>
    <circle cx="7.16" cy="18.37" r="0.6" stroke="none" fill="currentColor"/>
    <circle cx="11" cy="19.94" r="0.6" stroke="none" fill="currentColor"/>
  </g>
</svg>)SVG";

// https://github.com/tabler/tabler-icons/blob/master/icons/rotate-clockwise-2.svg - modified
static const char* gIconRotateRight =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.9" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <path stroke="none" d="M0 0h24v24H0z" fill="none"/>
  <path d="M9 4.55a8 8 0 0 1 6 14.9m0 -5.45v6h6"/>
  <circle cx="5.63" cy="7.16" r="0.6" stroke="none" fill="currentColor"/>
  <circle cx="4.06" cy="11" r="0.6" stroke="none" fill="currentColor"/>
  <circle cx="4.63" cy="15.1" r="0.6" stroke="none" fill="currentColor"/>
  <circle cx="7.16" cy="18.37" r="0.6" stroke="none" fill="currentColor"/>
  <circle cx="11" cy="19.94" r="0.6" stroke="none" fill="currentColor"/>
</svg>)";

// Win11 Fluent speaker_2 (body + two waves), sized/weighted for the Tabler
// toolbar row. Official path from @fluentui/svg-icons speaker_2_20_regular
// (MIT). Same 24px grid / scale 1 / fill-opacity as neighbors.
// https://github.com/microsoft/fluentui-system-icons
static const char* gIconSpeak =
    R"SPEAK(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none">
  <rect x="0" y="0" width="24" height="24" fill="none"/>
  <g transform="translate(12 12) scale(1) translate(-10 -10)">
    <path fill="currentColor" fill-opacity="0.82" d="M12 3a1 1 0 0 0-1.68-.73l-3.88 3.6A.5.5 0 0 1 6.1 6H3.5C2.67 6 2 6.67 2 7.5v5c0 .83.67 1.5 1.5 1.5h2.6a.5.5 0 0 1 .34.13l3.88 3.6a1 1 0 0 0 1.68-.74zM7.12 6.6 11 3v14l-3.88-3.6A1.5 1.5 0 0 0 6.1 13H3.5a.5.5 0 0 1-.5-.5v-5c0-.28.22-.5.5-.5h2.6c.38 0 .75-.14 1.02-.4m8.14-1.97a.5.5 0 0 1 .7.04 8 8 0 0 1 0 10.66.5.5 0 0 1-.74-.66 7 7 0 0 0 0-9.34.5.5 0 0 1 .04-.7m-1.18 8.3a.5.5 0 0 1-.18-.68 4.5 4.5 0 0 0 0-4.5.5.5 0 1 1 .86-.5 5.5 5.5 0 0 1 0 5.5.5.5 0 0 1-.68.18"/>
  </g>
</svg>)SPEAK";

static const char* gIconPauseSpeaking =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <path stroke="none" d="M0 0h24v24H0z" fill="none"/>
  <path d="M6 5v14" />
  <path d="M18 5v14" />
</svg>)";

// https://github.com/tabler/tabler-icons/blob/master/icons/arrow-back-up.svg
static const char* gIconNavigateBack =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.9" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M9 14l-4 -4l4 -4" />
  <path d="M5 10h11a4 4 0 1 1 0 8h-1" />
</svg>)";

// https://github.com/tabler/tabler-icons/blob/master/icons/arrow-forward-up.svg
static const char* gIconNavigateForward =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.9" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M15 14l4 -4l-4 -4" />
  <path d="M19 10h-11a4 4 0 1 0 0 8h1" />
</svg>)";

static const char* gIconSearch =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <circle cx="10" cy="10" r="7" />
  <line x1="21" y1="21" x2="15" y2="15" />
</svg>)";

static const char* gIconChevronUp =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <polyline points="6 15 12 9 18 15" />
</svg>)";

static const char* gIconChevronDown =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <polyline points="6 9 12 15 18 9" />
</svg>)";

// Document colors follow the theme: portrait page with text lines.
static const char* gIconDocColorFollowTheme =
    R"DOCORIG(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <g transform="translate(12 12) scale(0.92) translate(-12 -12)">
    <rect x="5" y="3" width="14" height="18" rx="2" />
    <line x1="8" y1="8" x2="16" y2="8" />
    <line x1="8" y1="12" x2="16" y2="12" />
    <line x1="8" y1="16" x2="13" y2="16" />
  </g>
</svg>)DOCORIG";

// https://github.com/tabler/tabler-icons/blob/master/icons/moon.svg - scaled down to match sun icon
static const char* gIconThemeMoon =
    R"MOON(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <g transform="translate(12 12) scale(0.92) translate(-12 -12)">
    <path d="M12 3c.132 0 .263 0 .393 0a7.5 7.5 0 0 0 7.92 12.446a9 9 0 1 1 -8.313 -12.454z" />
  </g>
</svg>)MOON";

static const char* gIconThemeSun =
    R"SUN(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <circle cx="12" cy="12" r="4" />
  <path d="M12 3v2m0 14v2M3 12h2m14 0h2M5.6 5.6 7 7m10 10 1.4 1.4m0-12.8L17 7M7 17l-1.4 1.4" />
</svg>)SUN";

// magic wand: smart document color mode
static const char* gIconDocColorAuto =
    R"DOCAUTO(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.9" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M4.25 19.75L15.6 8.4" />
  <path d="M13.9 6.7L17.3 10.1" />
  <path d="M17.5 2.8V5.2" />
  <path d="M17.5 8V10.4" />
  <path d="M13.7 6.6H16.1" />
  <path d="M18.9 6.6H21.3" />
  <path d="M8.1 3.5V5.1" />
  <path d="M7.3 4.3H8.9" />
  <path d="M20 14.2V15.8" />
  <path d="M19.2 15H20.8" />
</svg>)DOCAUTO";

// Original document colors: broken chain.
static const char* gIconDocColorOriginal =
    R"DOCFOLLOW(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.9" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <g transform="rotate(-34 12 12)">
    <path d="M10 9H5.75a3 3 0 0 0 0 6H10M14 9h4.25a3 3 0 0 1 0 6H14" />
  </g>
  <path d="M8 6.1 6.3 4.4M10.5 4.9 10 2.8M15.8 17.7l1.7 1.7m-4.1-.1v2.1" />
</svg>)DOCFOLLOW";

// Translate-style word lookup: corner swap arrows + Latin a + hiragana (Tabler language-hiragana, scaled)
static const char* gIconDictionary =
    R"DICT(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <g transform="translate(12 12) scale(0.86) translate(-12 -12)" stroke-width="1.16">
    <path d="M9 4.5a4.5 4.5 0 0 0 -4.5 4.5" />
    <path d="M4.5 9l1.25 0" />
    <path d="M4.5 9l0 -1.25" />
    <path d="M15 19.5a4.5 4.5 0 0 0 4.5 -4.5" />
    <path d="M19.5 15l-1.25 0" />
    <path d="M19.5 15l0 1.25" />
    <path d="M4 19v-5a2 2 0 1 1 4 0v5" />
    <path d="M4 16h4" />
    <g transform="translate(9.5 0) scale(0.88)">
      <path d="M4 5h7" />
      <path d="M7 4c0 4.846 0 7 .5 8" />
      <path d="M10 8.5c0 2.286 -2 4.5 -3.5 4.5s-2.5 -1.135 -2.5 -2c0 -2 1 -3 3 -3s5 .57 5 2.857c0 1.524 -.667 2.571 -2 3.143" />
    </g>
  </g>
</svg>)DICT";

// https://github.com/tabler/tabler-icons/blob/master/icons/list.svg
// Same 1px stroke as the toolbar; scale the glyph only (stroke stays 1).
static const char* gIconHomeList =
    R"LIST(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.85" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <g transform="translate(12 12) scale(1.18) translate(-12 -12)">
    <line x1="9" y1="6" x2="20" y2="6" />
    <line x1="9" y1="12" x2="20" y2="12" />
    <line x1="9" y1="18" x2="20" y2="18" />
    <circle cx="5" cy="6" r="1" fill="currentColor" stroke="none" />
    <circle cx="5" cy="12" r="1" fill="currentColor" stroke="none" />
    <circle cx="5" cy="18" r="1" fill="currentColor" stroke="none" />
  </g>
</svg>)LIST";

// https://github.com/tabler/tabler-icons/blob/master/icons/layout-grid.svg
static const char* gIconHomeThumbnails =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <rect x="4" y="4" width="6" height="6" rx="1" />
  <rect x="14" y="4" width="6" height="6" rx="1" />
  <rect x="4" y="14" width="6" height="6" rx="1" />
  <rect x="14" y="14" width="6" height="6" rx="1" />
</svg>)";

#define HOME_GRID_START                                                                                                                                                                           \
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.76" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">)" \
    R"(<rect x="0" y="0" width="24" height="24" stroke="none" />)"

#define HOME_GRID_RECTS                                                \
    R"(<rect x="3.75" y="4.75" width="6.5" height="5.5" rx="1.1" />)"  \
    R"(<rect x="13.75" y="4.75" width="6.5" height="5.5" rx="1.1" />)" \
    R"(<rect x="3.75" y="13.75" width="6.5" height="5.5" rx="1.1" />)" \
    R"(<rect x="13.75" y="13.75" width="6.5" height="5.5" rx="1.1" />)"

static const char* gIconHomeLandscape = HOME_GRID_START HOME_GRID_RECTS "</svg>";
static const char* gIconHomePortrait =
    HOME_GRID_START R"GRID(<g transform="rotate(90 12 12)">)GRID" HOME_GRID_RECTS "</g></svg>";

#undef HOME_GRID_RECTS
#undef HOME_GRID_START

// Recently opened: official Microsoft Fluent UI System Icons "History 20
// Regular", geometry used verbatim:
// https://github.com/microsoft/fluentui-system-icons/blob/main/assets/History/SVG/ic_fluent_history_20_regular.svg
// Only fill="#212121" is changed to fill="currentColor" so the icon follows
// the theme like the other toolbar icons (DrawSvgIcon swaps currentColor for
// the theme text color). The toolbar renders home icons at ~20px, matching
// this icon's native 20px grid. The background rect (like in the Tabler
// icons) is required by DrawSvgIcon's transparency keying: BlitPixmap marks
// pixels equal to the theme background color as transparent; without it the
// MuPDF pixmap's white base would show as an opaque white square.
// fill-opacity compensates visual weight: the Tabler toolbar icons render a
// ~0.83px stroke (stroke-width 1 on a 24px grid scaled to 20px) whose
// antialiased coverage integrates to pi*0.83/4 ~= 0.65, while this icon's
// native 1:1 fill strokes are ~1.5px solid. fill-opacity is a paint
// property; the official path geometry is untouched.
static const char* gIconHomeHistory =
    R"HIST(<svg width="20" height="20" viewBox="0 0 20 20" fill="none" xmlns="http://www.w3.org/2000/svg">
<rect x="-1" y="-1" width="22" height="22" fill="none"/>
<path d="M10 4C13.3137 4 16 6.68629 16 10C16 13.3137 13.3137 16 10 16C6.68629 16 4 13.3137 4 10C4 9.84443 4.00591 9.69034 4.0175 9.53793C4.03845 9.26258 3.83222 9.02239 3.55687 9.00144C3.28152 8.98049 3.04133 9.18673 3.02038 9.46207C3.00687 9.6397 3 9.8191 3 10C3 13.866 6.13401 17 10 17C13.866 17 17 13.866 17 10C17 6.13401 13.866 3 10 3C8.04094 3 6.27012 3.80499 5 5.10109V3.5C5 3.22386 4.77614 3 4.5 3C4.22386 3 4 3.22386 4 3.5V6.5C4 6.77614 4.22386 7 4.5 7H7.5C7.77614 7 8 6.77614 8 6.5C8 6.22386 7.77614 6 7.5 6H5.52772C6.62683 4.77191 8.2234 4 10 4ZM10 6.5C10 6.22386 9.77614 6 9.5 6C9.22386 6 9 6.22386 9 6.5V10.5C9 10.7761 9.22386 11 9.5 11H12.5C12.7761 11 13 10.7761 13 10.5C13 10.2239 12.7761 10 12.5 10H10V6.5Z" fill="currentColor" fill-opacity="0.65"/>
</svg>)HIST";

// https://github.com/tabler/tabler-icons/blob/master/icons/outline/flame.svg
// Same 1px stroke as the toolbar after scale.
static const char* gIconHomeFrequent =
    R"FLAME(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.83" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <g transform="translate(12 10.8) scale(1.2) translate(-12 -12)">
    <path d="M12 12c2 -2.96 0 -7 -1 -8c0 3.038 -1.773 4.741 -3 6c-1.226 1.26 -2 3.24 -2 5a6 6 0 1 0 12 0c0 -1.532 -1.056 -3.94 -2 -5c-1.786 3 -2.791 3 -4 2z" />
  </g>
</svg>)FLAME";

// https://github.com/tabler/tabler-icons/blob/master/icons/x.svg
static const char* gIconClose =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <line x1="18" y1="6" x2="6" y2="18" />
  <line x1="6" y1="6" x2="18" y2="18" />
</svg>)";

// https://github.com/tabler/tabler-icons/blob/master/icons/pin.svg
static const char* gIconPin =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M15 4.5l4.5 4.5" />
  <path d="M14.5 9.5l-5 5" />
  <path d="M16 3l5 5l-4 1l-4 4l-1 4l-5 -5l4 -1l4 -4z" />
  <path d="M9 15l-4.5 4.5" />
  <path d="M14 18l-3 3" />
</svg>)";

// tabler arrows-diagonal: expand the compact find bar into a floating window
static const char* gIconArrowsDiagonal =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M16 4l4 0l0 4" />
  <path d="M14 10l6 -6" />
  <path d="M8 20l-4 0l0 -4" />
  <path d="M4 20l6 -6" />
</svg>)";

// tabler arrows-diagonal-minimize-2: dock the floating window back to the bar
static const char* gIconArrowsDiagonalMinimize =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M16 20l0 -4l4 0" />
  <path d="M14 14l6 6" />
  <path d="M8 4l0 4l-4 0" />
  <path d="M4 4l6 6" />
</svg>)";

// Custom "font size" icons: A with superscript - / + (tabler stroke style).
static const char* gIconEbookFontSizeDecrease =
    R"FONTDEC(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <g transform="translate(12 12) scale(0.85) translate(-12 -12)">
    <line x1="4.5" y1="19.5" x2="10.5" y2="4.5"/>
    <line x1="10.5" y1="4.5" x2="16.5" y2="19.5"/>
    <line x1="6.8" y1="14" x2="14.2" y2="14"/>
    <line x1="18" y1="6.5" x2="22" y2="6.5"/>
  </g>
</svg>)FONTDEC";

static const char* gIconEbookFontSizeIncrease =
    R"FONTINC(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <g transform="translate(12 12) scale(0.85) translate(-12 -12)">
    <line x1="4.5" y1="19.5" x2="10.5" y2="4.5"/>
    <line x1="10.5" y1="4.5" x2="16.5" y2="19.5"/>
    <line x1="6.8" y1="14" x2="14.2" y2="14"/>
    <line x1="20" y1="5.5" x2="20" y2="9.5"/>
    <line x1="18" y1="7.5" x2="22" y2="7.5"/>
  </g>
</svg>)FONTINC";

static const char* gIconEpubParagraphLayout =
    R"SVG(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1.1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect width="24" height="24" stroke="none"/>
  <rect x="5.25" y="3.75" width="13.5" height="16.5" rx="1.5"/>
  <path d="M8.5 10h7m-7 4h7"/>
</svg>)SVG";

static const char* gIconEpubParagraphSpacing =
    R"SVG(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1.25" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect width="24" height="24" stroke="none"/>
  <path d="M4.5 5.25h15m-15 3h15m-15 7.5h15m-15 3h15"/>
</svg>)SVG";

static const char* gIconEpubLineSpacing =
    R"SVG(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1.25" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect width="24" height="24" stroke="none"/>
  <path d="M6.75 4.5v15M4.25 7 6.75 4.5 9.25 7M4.25 17l2.5 2.5 2.5-2.5M12 5.25h8m-8 6h8m-8 6h8"/>
</svg>)SVG";

static const char* gIconEpubFirstLineIndent =
    R"SVG(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1.25" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect width="24" height="24" stroke="none"/>
  <path d="M4 5.25h4m-2-2 2 2-2 2m5-2h8M4 11.25h15M4 17.25h15"/>
</svg>)SVG";

static const char* gIconEpubTextAlign =
    R"SVG(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1.25" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect width="24" height="24" stroke="none"/>
  <path d="M4.5 5.25h15m-15 6h10.5m-10.5 6h15"/>
</svg>)SVG";

static const char* gIconEpubLayoutReset =
    R"SVG(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1.25" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect width="24" height="24" stroke="none"/>
  <path d="M5 6v5h5M5 11a7.2 7.2 0 1 1 2.6 6.3"/>
</svg>)SVG";

static const char* gIconAnnotText =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M5 4h14a2 2 0 0 1 2 2v9a2 2 0 0 1 -2 2h-5l-5 3v-3h-4a2 2 0 0 1 -2 -2v-9a2 2 0 0 1 2 -2" />
</svg>)";

static const char* gIconAnnotSquare =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <rect x="4" y="4" width="16" height="16" rx="2" />
</svg>)";

static const char* gIconAnnotSquareArea =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.85" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <rect x="4" y="4" width="16" height="16" rx="2" />
  <rect x="7.5" y="7.5" width="9" height="9" rx="1.5" stroke-width="0.75" stroke-opacity="0.8" />
</svg>)";

static const char* gIconAnnotCircle =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <circle cx="12" cy="12" r="8" />
</svg>)";

static const char* gIconAnnotLine =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <line x1="5" y1="19" x2="19" y2="5" />
</svg>)";

static const char* gIconAnnotPolyLine =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <polyline points="4 17 9 8 14 15 20 6" />
</svg>)";

static const char* gIconAnnotInk =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M4 18 L8 14 L14 11 L20 5" />
</svg>)";

// Closed stamp outline. A 1px stroke reads heavier than the square and circle,
// so this matches the lighter frame used by the open, print, and free-text icons.
static const char* gIconAnnotStamp =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.75" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none" fill="none"/>
  <path d="M12 3.5 C9.9 3.5 8.3 5.1 8.3 7.1 C8.3 8.5 9 9.7 10 10.4 V12.7 C10 13.3 9.6 13.7 9 13.7 H6.8 C5.8 13.7 5 14.5 5 15.5 V18.5 H19 V15.5 C19 14.5 18.2 13.7 17.2 13.7 H15 C14.4 13.7 14 13.3 14 12.7 V10.4 C15 9.7 15.7 8.5 15.7 7.1 C15.7 5.1 14.1 3.5 12 3.5 Z" fill="none"/>
</svg>)";

// Compact four-corner expand icon. Reduce the filled path's opacity so its
// visual weight matches the neighboring 1px toolbar strokes.
static const char* gIconFullscreen =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 1024 1024">
  <rect x="0" y="0" width="1024" height="1024" stroke="none" fill="none"></rect>
  <path d="M285.866667 810.666667H384v42.666666H213.333333v-170.666666h42.666667v98.133333l128-128 29.866667 29.866667-128 128z m494.933333 0l-128-128 29.866667-29.866667 128 128V682.666667h42.666666v170.666666h-170.666666v-42.666666h98.133333zM285.866667 256l128 128-29.866667 29.866667-128-128V384H213.333333V213.333333h170.666667v42.666667H285.866667z m494.933333 0H682.666667V213.333333h170.666666v170.666667h-42.666666V285.866667l-128 128-29.866667-29.866667 128-128z" fill="currentColor" fill-opacity="0.66"></path>
</svg>)";

// Matching 4-corner inward when already fullscreen (tabler arrows-minimize).
// Background rect must be fill="none" so DrawSvgIcon can key transparency.
static const char* gIconFullscreenExit =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none" fill="none"/>
  <path d="M5 9l4 0l0 -4" />
  <path d="M3 3l6 6" />
  <path d="M5 15l4 0l0 4" />
  <path d="M3 21l6 -6" />
  <path d="M19 9l-4 0l0 -4" />
  <path d="M15 9l6 -6" />
  <path d="M19 15l-4 0l0 4" />
  <path d="M15 15l6 6" />
</svg>)";

// https://github.com/tabler/tabler-icons/blob/master/icons/outline/scan.svg
// Slightly scaled down so Active wells don't look overfilled next to neighbors.
static const char* gIconOcr =
    R"OCR(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1.15" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <g transform="translate(12 12) scale(0.92) translate(-12 -12)">
    <path d="M4 7v-1a2 2 0 0 1 2 -2h2" />
    <path d="M4 17v1a2 2 0 0 0 2 2h2" />
    <path d="M16 4h2a2 2 0 0 1 2 2v1" />
    <path d="M16 20h2a2 2 0 0 0 2 -2v-1" />
    <path d="M5 12l14 0" />
  </g>
</svg>)OCR";

// locate: user pin (1024 filled icon → 24 outline, same stroke as link/merge/close)
static const char* gIconMapPin =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <circle cx="12" cy="10.1" r="2.3" />
  <path d="M12 21c-3.6-5.4-6.8-8.2-6.8-11a6.8 6.8 0 0 1 13.6 0c0 2.8-3.2 5.6-6.8 11z" />
</svg>)";

// merge next TOC row: rounded square + up/down chevrons (user icon, Tabler stroke)
static const char* gIconMergeUp =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <rect x="4" y="4" width="16" height="16" rx="3" />
  <path d="M9 10l3 -3l3 3" />
  <path d="M9 14l3 3l3 -3" />
</svg>)";

// tabler link: associate dest to current view
// list lines mapped to dest boxes (calibrate printed TOC pages)
static const char* gIconCalibrateToc =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <line x1="4" y1="8" x2="13" y2="8" />
  <rect x="15" y="6" width="4" height="4" />
  <line x1="4" y1="16" x2="13" y2="16" />
  <rect x="15" y="14" width="4" height="4" />
</svg>)";

static const char* gIconLink =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M9 15l6 -6" />
  <path d="M11 6l.463 -.536a5 5 0 0 1 7.071 7.072l-.534 .464" />
  <path d="M13 18l-.397 .534a5.068 5.068 0 0 1 -7.127 0a4.972 4.972 0 0 1 0 -7.071l.524 -.463" />
</svg>)";

static const char* gIconTrash =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M4 7h16M9 7V4h6v3M6 7l1 13h10l1 -13M10 10v7M14 10v7" />
</svg>)";

// Enhance Display — magic wand (same glyph formerly used for smart dark / auto doc color)
static const char* gIconDisplayFilter =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.9" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M4.25 19.75L15.6 8.4" />
  <path d="M13.9 6.7L17.3 10.1" />
  <path d="M17.5 2.8V5.2" />
  <path d="M17.5 8V10.4" />
  <path d="M13.7 6.6H16.1" />
  <path d="M18.9 6.6H21.3" />
  <path d="M8.1 3.5V5.1" />
  <path d="M7.3 4.3H8.9" />
  <path d="M20 14.2V15.8" />
  <path d="M19.2 15H20.8" />
</svg>)";

// https://github.com/tabler/tabler-icons/blob/main/icons/outline/bookmark.svg
static const char* gIconSidebarBookmarks =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M18 7v14l-6 -4l-6 4v-14a4 4 0 0 1 4 -4h4a4 4 0 0 1 4 4z" />
</svg>)";

// Add the current page to favorites.
static const char* gIconFavAdd =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <path d="M13 18l-2-1-5.3 2.8 1-6L2.4 9.6l6-.9L11 3.3l2.6 5.4 6 .9-4.3 4.2.2 1.4" />
  <path d="M19 15v7m-3.5-3.5h7" />
</svg>)";

static const char* gIconInsertPage =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <path d="M13 21H5V3h9l5 5v4m-5-9v5h5" />
  <path d="M19 15v7m-3.5-3.5h7" />
</svg>)";

// Minus: remove the selected favorite.
static const char* gIconFavRemove =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M5 12l14 0" />
</svg>)";

// https://github.com/tabler/tabler-icons/blob/main/icons/outline/star.svg
static const char* gIconSidebarFavorites =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M12 17.75l-6.172 3.245l1.179 -6.873l-5 -4.867l6.9 -1l3.086 -6.253l3.086 6.253l6.9 1l-5 4.867l1.179 6.873z" />
</svg>)";

// Pencil. Same 1px stroke as the other sidebar icons.
static const char* gIconSidebarAnnotations =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M4 20h4l10.5 -10.5a1.5 1.5 0 0 0 -4 -4l-10.5 10.5v4" />
  <path d="M13.5 6.5l4 4" />
</svg>)";

// User-supplied minimal robot AI glyph, using the theme foreground.
static const char* gIconSidebarAi =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="64 64 896 896" fill="none" stroke="none">
  <rect x="64" y="64" width="896" height="896" fill="none" stroke="none" />
  <path d="M329.142857 347.428571a18.285714 18.285714 0 0 1 2.139429 36.443429L329.142857 384h-36.571428a91.428571 91.428571 0 0 0-91.337143 87.460571L201.142857 475.428571v182.857143a91.428571 91.428571 0 0 0 87.460572 91.337143L292.571429 749.714286h438.857142a91.428571 91.428571 0 0 0 91.337143-87.460572L822.857143 658.285714V475.428571a91.428571 91.428571 0 0 0-87.460572-91.337142L731.428571 384h-36.571428a18.285714 18.285714 0 0 1-2.139429-36.443429L694.857143 347.428571h36.571428a128 128 0 0 1 127.926858 123.611429L859.428571 475.428571v182.857143a128 128 0 0 1-123.611428 127.926857L731.428571 786.285714H292.571429a128 128 0 0 1-127.926858-123.611428L164.571429 658.285714V475.428571a128 128 0 0 1 123.611428-127.926857L292.571429 347.428571h36.571428z m54.857143 146.285715a36.571429 36.571429 0 1 1 0 73.142857 36.571429 36.571429 0 0 1 0-73.142857z m256 0a36.571429 36.571429 0 1 1 0 73.142857 36.571429 36.571429 0 0 1 0-73.142857z m44.745143-254.061715a18.285714 18.285714 0 0 1 8.173714 24.521143C664.941714 320.128 581.924571 384 512 384s-152.941714-63.853714-180.918857-119.826286a18.285714 18.285714 0 0 1 32.694857-16.347428C386.084571 292.443429 457.581714 347.428571 512 347.428571s125.915429-55.003429 148.224-99.602285a18.285714 18.285714 0 0 1 24.521143-8.173715z" fill="currentColor" />
</svg>)";

// Quill outline. Same lighter stroke as the stamp so the closed shape does not
// sit darker than the neighboring annotation icons.
static const char* gIconAnnotSignature =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="0.75" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M16 9.6l.8 .8c-.8 2.4-3.2 4.8-6.4 5.2c-2.2 .2-3.4 1.8-4 4.4h-1.6c.8 -4.8 2.4 -16 14.4 -16c-.8 2.4-1.6 4-2.4 4.8z" />
</svg>)";

// The rounded frame is a lighter stroke than the square button so it does not
// read heavier than the neighboring outline icons. The T stays at 1px. Without
// the full-canvas rect, MuPDF antialiases the strokes against white, so on a
// dark toolbar the fringe stays opaque and the glyph looks heavier.
static const char* gIconAnnotFreeText =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <rect x="4" y="4" width="16" height="16" rx="2" stroke-width="0.75" />
  <path d="M8 8.5h8M12 8.5v7.5" />
</svg>)";

// User-supplied reset glyph; use the shared SVG renderer and theme foreground.
static const char* gIconResetAppearance =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 1024 1024">
  <rect width="1024" height="1024" fill="none" />
  <path fill="currentColor" d="M864 512a352 352 0 0 0-600.96-248.96c-15.744 15.872-40.704 42.88-63.232 67.648H320a32 32 0 1 1 0 64H128a31.872 31.872 0 0 1-32-32v-192a32 32 0 1 1 64 0v108.672c20.544-22.528 42.688-46.4 57.856-61.504a416 416 0 1 1 0 588.288 32 32 0 1 1 45.248-45.248A352 352 0 0 0 864 512z" />
</svg>)";

// Compact camera with an optical offset to align with neighboring toolbar icons.
static const char* gIconCapturePageRegion =
    R"SVG(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none">
  <rect width="24" height="24" stroke="none" />
  <g transform="translate(3.1 3.4) scale(0.017578125)" fill="currentColor" fill-opacity="0.72"><path d="M815.104 955.392H208.896c-79.872 0-144.384-64.512-144.384-144.384V365.568c0-79.872 64.512-144.384 144.384-144.384h37.888c27.648-95.232 40.96-106.496 48.128-113.664 26.624-24.576 61.44-37.888 97.28-37.888h239.616c38.912 0 74.752 15.36 102.4 41.984 6.144 6.144 17.408 17.408 44.032 109.568h37.888c79.872 0 144.384 64.512 144.384 144.384v331.776c0 17.408-13.312 30.72-30.72 30.72s-30.72-13.312-30.72-30.72V365.568c0-46.08-36.864-82.944-82.944-82.944h-60.416c-14.336 0-25.6-9.216-29.696-22.528-22.528-82.944-32.768-102.4-34.816-105.472-15.36-15.36-35.84-23.552-57.344-23.552H392.192c-20.48 0-39.936 7.168-55.296 21.504-2.048 3.072-13.312 22.528-37.888 107.52-4.096 13.312-15.36 22.528-29.696 22.528h-61.44c-46.08 0-82.944 36.864-82.944 82.944v445.44c0 46.08 36.864 82.944 82.944 82.944h606.208c46.08 0 82.944-36.864 82.944-82.944 0-17.408 13.312-30.72 30.72-30.72s30.72 13.312 30.72 30.72c1.024 78.848-63.488 144.384-143.36 144.384z"/><path d="M512 798.72c-126.976 0-229.376-103.424-229.376-229.376s102.4-230.4 229.376-230.4c126.976 0 229.376 103.424 229.376 229.376S638.976 798.72 512 798.72z m0-398.336c-93.184 0-167.936 75.776-167.936 167.936S418.816 737.28 512 737.28c93.184 0 167.936-75.776 167.936-167.936S605.184 400.384 512 400.384z"/></g>
</svg>)SVG";

// must match order in enum class TbIcon
// clang-format off
static const char* gIconLocateToc =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M10 7H7v3M14 7h3v3M7 14v3h3M17 14v3h-3" />
  <circle cx="12" cy="12" r="1.2" fill="currentColor" stroke="none" />
</svg>)";

// Upstream selection-toolbar glyphs (src/shared/SvgIcons.cpp). The full-canvas
// rect keeps antialiased edges from blending against white.
// Selection-toolbar glyphs share one ink box (about 4..20) and a 1px stroke.
// Paths that fill more of the 24px grid are scaled down; the group's
// stroke-width cancels that scale so the line weight stays the same.
static const char* gIconSelCopy =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M16 8v-2a2 2 0 0 0 -2 -2h-8a2 2 0 0 0 -2 2v8a2 2 0 0 0 2 2h2" />
  <rect x="8" y="8" width="12" height="12" rx="2" />
</svg>)";

static const char* gIconSelTranslate =
    R"SEL(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <g transform="translate(12 12) scale(0.88) translate(-12 -11.5)" stroke-width="1.136">
    <path d="M4 5h7" />
    <path d="M9 3v2c0 4.418 -2.239 8 -5 8" />
    <path d="M5 9c0 2.144 2.952 3.908 6.7 4" />
    <path d="M12 20l4 -9l4 9" />
    <path d="M19.1 18h-6.2" />
  </g>
</svg>)SEL";

static const char* gIconSelSpeak =
    R"SEL(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <g transform="translate(12 12) scale(0.9) translate(-12 -12)" stroke-width="1.111">
    <path d="M15 8a5 5 0 0 1 0 8" />
    <path d="M17.7 5a9 9 0 0 1 0 14" />
    <path d="M6 15h-2a1 1 0 0 1 -1 -1v-4a1 1 0 0 1 1 -1h2l3.5 -4.5a.8 .8 0 0 1 1.5 .5v14a.8 .8 0 0 1 -1.5 .5l-3.5 -4.5" />
  </g>
</svg>)SEL";

static const char* gIconSelHighlight =
    R"SEL(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <g transform="translate(12 12) scale(0.88) translate(-12 -12.5)" stroke-width="1.136">
    <path d="M4 17l4 3l10 -12a2.8 2.8 0 0 0 -4 -4l-10 13" />
    <path d="M12.5 6l4 3.5" />
    <path d="M3 21h18" />
  </g>
</svg>)SEL";

static const char* gIconSelUnderline =
    R"SEL(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <g transform="translate(12 12) scale(0.86) translate(-12 -12.5)" stroke-width="1.163">
    <path d="M6 4v7a6 6 0 0 0 12 0v-7" />
    <path d="M4 21h16" />
  </g>
</svg>)SEL";

static const char* gIconSelSquiggly =
    R"SEL(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <g transform="translate(12 12) scale(0.8) translate(-12 -13)" stroke-width="1.25">
    <path d="M6 3v7a6 6 0 0 0 12 0v-7" />
    <path d="M3 20c1.5 -3 3 3 4.5 0s3 3 4.5 0s3 3 4.5 0s3 3 4.5 0" />
  </g>
</svg>)SEL";

static const char* gIconSelStrikeOut =
    R"SEL(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <g transform="translate(12 12) scale(1.08) translate(-12 -12)" stroke-width="0.926">
    <path d="M16 6.5a5 3 0 0 0 -4 -1.5c-2.2 0 -4 1.1 -4 2.7c0 1.2 .9 2 2.8 2.6" />
    <path d="M13 13.2c2 .5 3 1.3 3 2.7c0 1.8 -1.8 3.1 -4.2 3.1a6 4 0 0 1 -4.8 -2" />
    <path d="M4 12h16" />
  </g>
</svg>)SEL";

// Cover: text rules above and below a hatched rectangle. The supplied diagonals
// run to the border; they are shortened by the stroke radius so round caps stay
// inside the rectangle. Stroke stays 1, matching the other selection glyphs.
static const char* gIconSelCover =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M3 4h18M3 20h18" />
  <rect x="3" y="8" width="18" height="8" rx="1" />
  <path d="M4 15 10 9M10 15 16 9M16 15 20 11" />
</svg>)";

// Stroke robot. The selection toolbar uses the sidebar's filled face instead.
static const char* gIconSelAi =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <path d="M12 4v2.6" />
  <path d="M10.2 4h3.6" />
  <rect x="4.2" y="7" width="15.6" height="12.2" rx="3.2" />
  <circle cx="8.8" cy="12.4" r="1.15" fill="currentColor" stroke="none" />
  <circle cx="15.2" cy="12.4" r="1.15" fill="currentColor" stroke="none" />
  <path d="M8.6 16.4c1.3 1.1 5.5 1.1 6.8 0" />
</svg>)";

// Look Up. Lucide Book A, https://lucide.dev/icons/book-a
// ISC License. Copyright (c) Lucide Contributors.
// Permission to use, copy, modify, and/or distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
// The book runs y=2..22; scale 0.8 lands it on the shared y=4..20 ink box.
// The group's stroke-width cancels that scale so the line stays 1px.
static const char* gIconSelLookup =
    R"SEL(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" stroke-width="1" stroke="currentColor" fill="none" stroke-linecap="round" stroke-linejoin="round">
  <rect x="0" y="0" width="24" height="24" stroke="none"></rect>
  <g transform="translate(12 12) scale(0.8) translate(-12 -12)" stroke-width="1.25">
    <path d="M4 19.5v-15A2.5 2.5 0 0 1 6.5 2H19a1 1 0 0 1 1 1v18a1 1 0 0 1-1 1H6.5a1 1 0 0 1 0-5H20" />
    <path d="m8 13 4-7 4 7m-6.9-2h5.7" />
  </g>
</svg>)SEL";

// New Chat. Same paths; scaled so the ink box and 1px stroke match the trash icon.
static const char* gIconNewConversation =
    R"SVG(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" width="16" height="16" fill="none" stroke="currentColor" stroke-linecap="round" stroke-linejoin="round">
  <g transform="translate(12 12) scale(0.842105263) translate(-12.5 -11.294)" stroke-width="1.1875">
    <path d="M12 3H6a3 3 0 0 0-3 3v9a3 3 0 0 0 3 3h1v2q0 1 1 .3l3-2.3h6a3 3 0 0 0 3-3v-3" />
    <path d="M18 2v8M14 6h8" />
  </g>
</svg>)SVG";

// Select AI Model. Same cube; same ink height, stroke, and center as trash.
static const char* gIconChooseModel =
    R"SVG(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" width="16" height="16" fill="none" stroke="currentColor" stroke-linecap="round" stroke-linejoin="round">
  <g transform="translate(12 12) scale(0.869565217) translate(-12 -12)" stroke-width="1.15">
    <path d="M12 2.8L19.8 7.2V16.8L12 21.2L4.2 16.8V7.2ZM4.2 7.2L12 11.6L19.8 7.2M12 11.6V21.2" />
  </g>
</svg>)SVG";

static const char* gIcons[] = {
    gIconFileOpen,
    gIconPrint,
    gIconPagePrev,
    gIconPageNext,
    gIconLayoutContinuous,
    gIconLayoutSinglePage,
    gIconZoomOut,
    gIconZoomIn,
    gIconSearchPrev,
    gIconSearchNext,
    gIconMatchCase,
    gIconMatchCase,  // TODO: remove this, is for compatiblity with bitmap icons
    gIconSave,
    gIconBookmark,
    gIconRotateLeft,
    gIconRotateRight,
    gIconDocColorOriginal,
    gIconThemeMoon,
    gIconDocColorAuto,
    gIconDocColorFollowTheme,
    gIconDictionary,
    gIconSpeak,
    gIconPauseSpeaking,
    gIconNavigateBack,
    gIconNavigateForward,
    gIconSearch,
    gIconChevronUp,
    gIconChevronDown,
    gIconHomeList,
    gIconHomeThumbnails,
    gIconHomeLandscape,
    gIconHomePortrait,
    gIconClose,
    gIconPin,
    gIconArrowsDiagonal,
    gIconArrowsDiagonalMinimize,
    gIconMatchWholeWord,
    gIconEbookFontSizeDecrease,
    gIconEbookFontSizeIncrease,
    gIconAnnotText,
    gIconAnnotSquare,
    gIconAnnotSquareArea,
    gIconAnnotCircle,
    gIconAnnotLine,
    gIconAnnotInk,
    gIconOcr,
    gIconMapPin,
    gIconMergeUp,
    gIconLink,
    gIconCalibrateToc,
    gIconAnnotStamp,
    gIconFullscreen,
    gIconFullscreenExit,
    gIconHomeHistory,
    gIconHomeFrequent,
    gIconTrash,
    gIconDisplayFilter,
    gIconSidebarBookmarks,
    gIconSidebarFavorites,
    gIconFavAdd,
    gIconFavRemove,
    gIconAnnotSignature,
    gIconSidebarAi,
    gIconSidebarAnnotations,
    gIconAnnotFreeText,
    gIconResetAppearance,
    gIconRotate180,
    gIconCapturePageRegion,
    gIconRelatedSearch,
    gIconLocateToc,
    gIconLayoutFacing,
    gIconEpubParagraphLayout,
    gIconEpubParagraphSpacing,
    gIconEpubLineSpacing,
    gIconEpubFirstLineIndent,
    gIconEpubTextAlign,
    gIconEpubLayoutReset,
    gIconInsertPage,
    gIconPdfSplitView,
    gIconStackedSplitView,
    gIconAnnotPolyLine,
    gIconSelCopy,
    gIconSelTranslate,
    gIconSelSpeak,
    gIconSelHighlight,
    gIconSelUnderline,
    gIconSelSquiggly,
    gIconSelStrikeOut,
    gIconSelCover,
    gIconSelAi,
    gIconThemeSun,
    gIconSelLookup,
    gIconNewConversation,
    gIconChooseModel,
};
// clang-format on

const char* GetSvgIcon(TbIcon idx) {
    int n = (int)idx;
    ReportIf(n < 0 || n >= dimofi(gIcons));
    if (n >= dimofi(gIcons)) {
        return nullptr;
    }
    return gIcons[n];
}
