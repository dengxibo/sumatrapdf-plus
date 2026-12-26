/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#pragma once

// Overlay scrollbar - a semi-transparent top-level window that acts like
// a standard Windows scrollbar but floats over the owner window.

extern int gThickVisibilityDistance;
extern bool gOverlayScrollbarSuppressThick;

struct OverlayScrollbar {
    enum class Type {
        Vert,
        Horz,
    };

    // Smart: thin/thick transitions based on mouse proximity
    // Thick: always shown thick, no transitions
    enum class Mode {
        Smart,
        Thick,
        Standard, // opaque child, permanently reserved document gutter
        AutoHide, // same opaque child and gutter, only the thumb auto-hides
    };

    enum class State {
        Hidden,         // not active, not shown
        SmartInvisible, // active but auto-hidden (Smart mode)
        SmartThin,      // shown thin (Smart mode)
        SmartThick,     // shown thick (Smart mode)
        AlwaysThick,    // always shown thick (Thick mode)
    };

    HWND hwnd = nullptr;      // the scrollbar top-level window
    HWND hwndOwner = nullptr; // positioned relative to this window; receives scroll messages
    Type type = Type::Vert;
    Mode mode = Mode::Smart;

    // scroll state (mirrors SCROLLINFO)
    int nMin = 0;
    int nMax = 0;
    uint nPage = 0;
    int nPos = 0;
    int nTrackPos = 0;

    int thinWidth = 0;
    int thickWidth = 0;

    // auto-hide timing (milliseconds)
    int showAfterScrollMs = 5000;    // how long to show thin bar after scroll info update
    int hideAfterMouseStopMs = 3000; // hide after mouse stops moving

    // internal state
    State state = State::Hidden;
    bool isDragging = false; // user is dragging the thumb
    int dragStartY = 0;      // mouse Y (or X for horz) when drag started
    int dragStartPos = 0;    // nPos when drag started
    bool mouseOverTrack = false;
    // Optional track in hwndOwner client coordinates. Empty uses the owner edge.
    bool useTrackRect = false;
    int trackX = 0;
    int trackY = 0;
    int trackDx = 0;
    int trackDy = 0;
    // thumb color fade: 0 = idle color, 1 = hover color
    float hoverMix = 0.f;
    DWORD hoverTick = 0;
    bool hoverAnimating = false;

    // repeat-scroll state (for held arrow/track clicks)
    UINT repeatScrollCode = 0;    // SB_LINEUP, SB_PAGEDOWN, etc.; 0 = not repeating
    bool repeatIsInitial = false; // true = waiting for initial delay, false = repeating

    // timer IDs
    static constexpr UINT_PTR kTimerAutoHide = 1;
    static constexpr UINT_PTR kTimerRepeatScroll = 2;
    static constexpr UINT_PTR kTimerHoverFade = 3;
};

OverlayScrollbar* OverlayScrollbarCreate(HWND hwndOwner, OverlayScrollbar::Type type,
                                         OverlayScrollbar::Mode mode = OverlayScrollbar::Mode::Smart);
bool ScrollbarsAreHidden();
OverlayScrollbar::Mode ScrollbarsOverlayMode();
void OverlayScrollbarDestroy(OverlayScrollbar* sb);

// Same API as SetScrollInfo / GetScrollInfo
void OverlayScrollbarSetInfo(OverlayScrollbar* sb, const SCROLLINFO* si, bool redraw);
void OverlayScrollbarGetInfo(OverlayScrollbar* sb, SCROLLINFO* si);

// Call when owner window moves/resizes
void OverlayScrollbarUpdatePos(OverlayScrollbar* sb);

// Show/hide
void OverlayScrollbarShow(OverlayScrollbar* sb, bool show);
void OverlayScrollbarHide(OverlayScrollbar* sb);

// Change the scrollbar mode (Smart vs Thick)
void OverlayScrollbarSetMode(OverlayScrollbar* sb, OverlayScrollbar::Mode mode);
// Place the scrollbar on a sub-rectangle of the owner, in owner client pixels.
// Pass dx <= 0 or dy <= 0 to return to the owner edge.
void OverlayScrollbarSetTrackRect(OverlayScrollbar* sb, int x, int y, int dx, int dy);
// returns true if scrollbar is visible (thin, thick, or always thick)
bool IsOverlayScrollbarVisible(OverlayScrollbar* sb);
bool IsOverlayScrollbarActive(OverlayScrollbar* sb);
void OverlayScrollbarRedraw(OverlayScrollbar* sb);

// Self-drawn scrollbar in a gutter reserved by a custom host. The host owns
// its scroll range and never creates a native non-client scrollbar.
void SidebarScrollbarSync(HWND host);
bool SidebarScrollbarTrackPosition(HWND host, int* pos);
// Self-drawn hosts reserve this width inside their client area and never
// create a native non-client scrollbar.
void SidebarScrollbarSetInfo(HWND host, const SCROLLINFO& info, int width);
void SidebarScrollbarCancelTracking(HWND host);
const WCHAR* RegisterCustomScrollbar();
void UpdateTextScrollbar(HWND edit, int contentHeight = -1, int viewportHeight = -1);
void TextScrollbarSetTrackColor(HWND edit, COLORREF bg);
bool TextScrollbarNeedsScrolling(HWND edit);
bool TestCanvasScrollbars();
