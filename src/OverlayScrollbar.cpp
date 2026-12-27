/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/Dpi.h"
#include "utils/GdiPlusUtil.h"
#include "utils/WinUtil.h"

#include "OverlayScrollbar.h"
#include "Theme.h"

int FrameResizeCornerHitTest(HWND hwnd);

typedef void (*FindScrollbarTickFn)(int x, int y, int dx, int dy, COLORREF col, void* ctx);
void EnumFindScrollbarTicks(HWND owner, int trackX, int trackY, int trackDx, int trackDy, FindScrollbarTickFn fn,
                            void* ctx);
#include <richedit.h>

bool IsSidebarSplitterLiveDrag();

#define OVERLAY_SCROLLBAR_CLASS L"SUMATRA_OVERLAY_SCROLLBAR"

static bool gScrollbarClassRegistered = false;

// distance in pixels from scrollbar edge at which it transitions to thick
int gThickVisibilityDistance = 32;
bool gOverlayScrollbarSuppressThick = false;
// if true, draw small filled triangles instead of chevrons
static bool gThickArrows = true;

// all live overlay scrollbars, for global mouse tracking
static Vec<OverlayScrollbar*> gAllScrollbars;
static UINT_PTR gMouseTrackTimer = 0;
static POINT gLastMousePos = {-1, -1};
static constexpr UINT_PTR kMouseTrackTimerID = 100;
static constexpr int kMouseTrackIntervalMs = 50;

static COLORREF LerpColor(COLORREF a, COLORREF b, float t) {
    auto mix = [t](int x, int y) { return (BYTE)(x + (y - x) * t + 0.5f); };
    return RGB(mix(GetRValue(a), GetRValue(b)), mix(GetGValue(a), GetGValue(b)), mix(GetBValue(a), GetBValue(b)));
}

static COLORREF ScrollbarThumbColor(COLORREF track, bool hover, int accent) {
    if (ThemeUsesEyeCareChrome()) {
        // Keep the current track hue visible across warmth and custom tints.
        return LerpColor(track, ThemeWindowTextColor(), hover ? 0.62f : 0.44f);
    }
    return AccentColor(track, accent);
}

// Derive scrollbar colors from current theme
static COLORREF ThemeTrackColor() {
    if (ThemeUsesDarkChrome() && !ThemeUsesBlackChrome()) {
        return ThemeWindowBackgroundColor();
    }
    return ThemeControlBackgroundColor();
}

static COLORREF ThemeThumbColor() {
    COLORREF bg = ThemeTrackColor();
    return ScrollbarThumbColor(bg, false, 100);
}

static COLORREF ThemeThumbHoverColor() {
    COLORREF bg = ThemeTrackColor();
    return ScrollbarThumbColor(bg, true, 140);
}

static COLORREF ThemeArrowColor() {
    return ThemeThumbHoverColor();
}

static constexpr int kHoverFadeMs = 150;
static constexpr UINT kHoverFadeFrameMs = 15;

// Advances mix toward target by the elapsed share of kHoverFadeMs.
// Returns true while the fade is still running.
static bool StepHoverFade(float& mix, DWORD& tick, bool hot) {
    DWORD now = GetTickCount();
    float step = (float)(now - tick) / kHoverFadeMs;
    tick = now;
    float target = hot ? 1.f : 0.f;
    mix = mix < target ? std::min(target, mix + step) : std::max(target, mix - step);
    return mix != target;
}
static constexpr int kMinThumbSize = 20;
static constexpr BYTE kAlphaThin = 180;
static constexpr BYTE kAlphaThick = 220;

using State = OverlayScrollbar::State;

static bool IsThick(OverlayScrollbar* sb) {
    if (sb->mode == OverlayScrollbar::Mode::AutoHide) return true;
    return sb->state == State::SmartThick || sb->state == State::AlwaysThick;
}

static bool IsVisible(OverlayScrollbar* sb) {
    return sb->state == State::SmartThin || sb->state == State::SmartThick || sb->state == State::AlwaysThick;
}

// scrollbar is active: shown or auto-hidden but ready to appear
static bool IsActive(OverlayScrollbar* sb) {
    return sb->state != State::Hidden;
}

static int ScaledWidth(OverlayScrollbar* sb, bool thick) {
    return thick ? sb->thickWidth : sb->thinWidth;
}

static bool IsVert(OverlayScrollbar* sb) {
    return sb->type == OverlayScrollbar::Type::Vert;
}

static bool IsStandard(OverlayScrollbar* sb) {
    return sb->mode == OverlayScrollbar::Mode::Standard || sb->mode == OverlayScrollbar::Mode::AutoHide;
}

static bool IsAutoHide(OverlayScrollbar* sb) {
    return sb->mode == OverlayScrollbar::Mode::AutoHide;
}

static int StandardHorizontalInset(OverlayScrollbar* sb) {
    if (!IsStandard(sb) || !IsVert(sb)) return 0;
    for (auto* other : gAllScrollbars) {
        if (other != sb && other->hwndOwner == sb->hwndOwner && IsStandard(other) && !IsVert(other) && IsActive(other))
            return other->thickWidth;
    }
    return 0;
}

// Get the track rect in client coords of the scrollbar window
static Rect GetTrackRect(OverlayScrollbar* sb) {
    RECT rc;
    GetClientRect(sb->hwnd, &rc);
    if (IsStandard(sb)) {
        return Rect(0, 0, rc.right, std::max(0L, rc.bottom - StandardHorizontalInset(sb)));
    }
    int arrowSize = 0;
    int gap = 0;
    if (IsThick(sb)) {
        arrowSize = IsVert(sb) ? (rc.right - rc.left) : (rc.bottom - rc.top);
        gap = DpiScale(sb->hwndOwner, 2);
    }
    int total = arrowSize + gap;
    if (IsVert(sb)) {
        return Rect(0, total, rc.right - rc.left, (rc.bottom - rc.top) - 2 * total);
    }
    return Rect(total, 0, (rc.right - rc.left) - 2 * total, rc.bottom - rc.top);
}

// Calculate thumb rect within the track
static Rect GetThumbRect(OverlayScrollbar* sb) {
    Rect track = GetTrackRect(sb);
    int range = sb->nMax - sb->nMin + 1;
    if (range <= 0 || (int)sb->nPage >= range) {
        return track;
    }

    int trackLen = IsVert(sb) ? track.dy : track.dx;
    int thumbLen = MulDiv(trackLen, (int)sb->nPage, range);
    if (thumbLen < DpiScale(sb->hwndOwner, kMinThumbSize)) {
        thumbLen = DpiScale(sb->hwndOwner, kMinThumbSize);
    }
    thumbLen = std::min(thumbLen, trackLen);

    int scrollableTrack = trackLen - thumbLen;
    int scrollableRange = range - (int)sb->nPage;
    int pos = sb->isDragging ? sb->nTrackPos : sb->nPos;
    int thumbOffset = 0;
    if (scrollableRange > 0) {
        thumbOffset = MulDiv(pos - sb->nMin, scrollableTrack, scrollableRange);
    }
    thumbOffset = std::clamp(thumbOffset, 0, scrollableTrack);

    if (IsVert(sb)) {
        return Rect(track.x, track.y + thumbOffset, track.dx, thumbLen);
    }
    return Rect(track.x + thumbOffset, track.y, thumbLen, track.dy);
}

static Rect GetArrowTopRect(OverlayScrollbar* sb) {
    RECT rc;
    GetClientRect(sb->hwnd, &rc);
    int arrowSize = IsVert(sb) ? (rc.right - rc.left) : (rc.bottom - rc.top);
    if (IsVert(sb)) {
        return Rect(0, 0, rc.right - rc.left, arrowSize);
    }
    return Rect(0, 0, arrowSize, rc.bottom - rc.top);
}

static Rect GetArrowBottomRect(OverlayScrollbar* sb) {
    RECT rc;
    GetClientRect(sb->hwnd, &rc);
    int arrowSize = IsVert(sb) ? (rc.right - rc.left) : (rc.bottom - rc.top);
    if (IsVert(sb)) {
        return Rect(0, (rc.bottom - rc.top) - arrowSize, rc.right - rc.left, arrowSize);
    }
    return Rect((rc.right - rc.left) - arrowSize, 0, arrowSize, rc.bottom - rc.top);
}

static void SendScrollMsg(OverlayScrollbar* sb, UINT scrollMsg, WPARAM wp) {
    SendMessageW(sb->hwndOwner, scrollMsg, wp, (LPARAM)sb->hwnd);
}

static UINT ScrollMsgForType(OverlayScrollbar* sb) {
    return IsVert(sb) ? WM_VSCROLL : WM_HSCROLL;
}

// Get scrollbar rect in screen coordinates (for thick size, used for proximity check)
static Rect GetScrollbarScreenRect(OverlayScrollbar* sb) {
    RECT ownerRc;
    GetWindowRect(sb->hwndOwner, &ownerRc);
    int scrollW = ScaledWidth(sb, true); // use thick width for proximity
    if (sb->useTrackRect && sb->trackDx > 0 && sb->trackDy > 0) {
        if (IsVert(sb)) {
            return Rect(ownerRc.left + sb->trackX + sb->trackDx - scrollW, ownerRc.top + sb->trackY, scrollW,
                        sb->trackDy);
        }
        return Rect(ownerRc.left + sb->trackX, ownerRc.top + sb->trackY + sb->trackDy - scrollW, sb->trackDx, scrollW);
    }
    if (IsVert(sb)) {
        return Rect(ownerRc.right - scrollW, ownerRc.top, scrollW, ownerRc.bottom - ownerRc.top);
    }
    return Rect(ownerRc.left, ownerRc.bottom - scrollW, ownerRc.right - ownerRc.left, scrollW);
}

// Distance from point to rect edge (0 if inside)
static int DistToRect(POINT pt, Rect rc) {
    int dx = 0;
    int dy = 0;
    if (pt.x < rc.x) {
        dx = rc.x - pt.x;
    } else if (pt.x >= rc.x + rc.dx) {
        dx = pt.x - (rc.x + rc.dx - 1);
    }
    if (pt.y < rc.y) {
        dy = rc.y - pt.y;
    } else if (pt.y >= rc.y + rc.dy) {
        dy = pt.y - (rc.y + rc.dy - 1);
    }
    if (dx == 0 && dy == 0) {
        return 0;
    }
    if (dx == 0) {
        return dy;
    }
    if (dy == 0) {
        return dx;
    }
    return (int)sqrt((double)(dx * dx + dy * dy));
}

// Check if hwnd is the same as or an ancestor of child
static bool IsOrIsParentOf(HWND hwnd, HWND child) {
    while (child) {
        if (child == hwnd) {
            return true;
        }
        child = GetParent(child);
    }
    return false;
}

static Rect ScrollbarThumbPaintRect(OverlayScrollbar* sb) {
    Rect thumb = GetThumbRect(sb);
    int width = std::min(DpiScale(sb->hwndOwner, 4), IsVert(sb) ? thumb.dx : thumb.dy);
    if (IsVert(sb)) {
        thumb.x += (thumb.dx - width) / 2;
        thumb.dx = width;
    } else {
        thumb.y += (thumb.dy - width) / 2;
        thumb.dy = width;
    }
    return thumb;
}

struct FindTickFill {
    HDC dc = nullptr;
    DWORD* pixels = nullptr;
    int w = 0;
    int h = 0;
    BYTE alpha = 255;
    HBRUSH brush = nullptr;
    COLORREF col = CLR_INVALID;
    bool any = false;
};

static void PaintOneFindTick(int x, int y, int dx, int dy, COLORREF col, void* p) {
    auto* ctx = (FindTickFill*)p;
    ctx->any = true;
    if (ctx->pixels) {
        BYTE a = ctx->alpha;
        BYTE r = (BYTE)MulDiv(GetRValue(col), a, 255);
        BYTE g = (BYTE)MulDiv(GetGValue(col), a, 255);
        BYTE b = (BYTE)MulDiv(GetBValue(col), a, 255);
        DWORD pixel = (a << 24) | (r << 16) | (g << 8) | b;
        int x0 = std::max(x, 0);
        int y0 = std::max(y, 0);
        int x1 = std::min(x + dx, ctx->w);
        int y1 = std::min(y + dy, ctx->h);
        for (int yy = y0; yy < y1; yy++) {
            for (int xx = x0; xx < x1; xx++) {
                ctx->pixels[yy * ctx->w + xx] = pixel;
            }
        }
        return;
    }
    if (!ctx->brush || ctx->col != col) {
        if (ctx->brush) {
            DeleteObject(ctx->brush);
        }
        ctx->brush = CreateSolidBrush(col);
        ctx->col = col;
    }
    RECT rc{x, y, x + dx, y + dy};
    FillRect(ctx->dc, &rc, ctx->brush);
}

static bool PaintFindTicks(OverlayScrollbar* sb, FindTickFill* ctx) {
    if (!IsVert(sb)) {
        return false;
    }
    // A fine ribbon on the same center as the thumb: two pixels of color past
    // each side, so a packed run still reads when the slider covers the middle.
    // The rest of the track stays paper.
    Rect track = GetTrackRect(sb);
    Rect lane = ScrollbarThumbPaintRect(sb);
    int over = std::max(DpiScale(sb->hwndOwner, 1), 2);
    int x = lane.x - over;
    int dx = lane.dx + over * 2;
    int x0 = track.x;
    int x1 = track.x + track.dx;
    if (x < x0) {
        dx -= x0 - x;
        x = x0;
    }
    if (x + dx > x1) {
        dx = x1 - x;
    }
    if (dx < 1) {
        return false;
    }
    EnumFindScrollbarTicks(sb->hwndOwner, x, track.y, dx, track.dy, PaintOneFindTick, ctx);
    if (ctx->brush) {
        DeleteObject(ctx->brush);
        ctx->brush = nullptr;
    }
    return ctx->any;
}

static void PaintRoundThumb(HDC dc, Rect thumb, COLORREF col) {
    int radius = std::min(thumb.dx, thumb.dy);
    HBRUSH brush = CreateSolidBrush(col);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    RoundRect(dc, thumb.x, thumb.y, thumb.x + thumb.dx, thumb.y + thumb.dy, radius, radius);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(brush);
}

static void PaintStandardScrollbar(OverlayScrollbar* sb, HDC dc) {
    RECT rc{};
    GetClientRect(sb->hwnd, &rc);
    HBRUSH bg = CreateSolidBrush(ThemeTrackColor());
    FillRect(dc, &rc, bg);
    DeleteObject(bg);
    FindTickFill ticks;
    ticks.dc = dc;
    PaintFindTicks(sb, &ticks);
    if (!IsVisible(sb)) {
        return;
    }
    Rect thumb = ScrollbarThumbPaintRect(sb);
    COLORREF thumbCol = LerpColor(ThemeThumbColor(), ThemeThumbHoverColor(), sb->hoverMix);
    PaintRoundThumb(dc, thumb, thumbCol);
}

// Standard bars paint as opaque children; smart/overlay bars use layered windows.
static void PaintScrollbar(OverlayScrollbar* sb) {
    if (IsStandard(sb)) {
        InvalidateRect(sb->hwnd, nullptr, FALSE);
        return;
    }
    if (!sb->hwnd || !IsWindowVisible(sb->hwnd)) {
        return;
    }

    RECT wrc;
    GetWindowRect(sb->hwnd, &wrc);
    int w = wrc.right - wrc.left;
    int h = wrc.bottom - wrc.top;
    if (w <= 0 || h <= 0) {
        return;
    }

    HDC hdcScreen = GetDC(nullptr);
    HDC hdcMem = CreateCompatibleDC(hdcScreen);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP hbmp = CreateDIBSection(hdcMem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HBITMAP hbmpOld = (HBITMAP)SelectObject(hdcMem, hbmp);

    memset(bits, 0, (size_t)w * h * 4);

    bool thick = IsThick(sb);
    // non-default themes define exact colors, so draw thick scrollbar fully opaque
    BYTE alpha = thick ? (ThemeUsesDarkChrome() ? 255 : kAlphaThick) : kAlphaThin;

    auto premultiply = [](COLORREF c, BYTE a) -> DWORD {
        BYTE r = (BYTE)MulDiv(GetRValue(c), a, 255);
        BYTE g = (BYTE)MulDiv(GetGValue(c), a, 255);
        BYTE b = (BYTE)MulDiv(GetBValue(c), a, 255);
        return (a << 24) | (r << 16) | (g << 8) | b;
    };

    auto fillRect = [&](Rect r, COLORREF color) {
        DWORD pixel = premultiply(color, alpha);
        DWORD* pixels = (DWORD*)bits;
        int x0 = std::max(r.x, 0);
        int y0 = std::max(r.y, 0);
        int x1 = std::min(r.x + r.dx, w);
        int y1 = std::min(r.y + r.dy, h);
        for (int y = y0; y < y1; y++) {
            for (int x = x0; x < x1; x++) {
                pixels[y * w + x] = pixel;
            }
        }
    };

    if (IsThick(sb)) {
        fillRect(Rect(0, 0, w, h), ThemeTrackColor());
    }

    FindTickFill ticks;
    ticks.pixels = (DWORD*)bits;
    ticks.w = w;
    ticks.h = h;
    ticks.alpha = alpha;
    PaintFindTicks(sb, &ticks);

    Rect thumbRc = ScrollbarThumbPaintRect(sb);
    COLORREF thumbCol = LerpColor(ThemeThumbColor(), ThemeThumbHoverColor(), sb->hoverMix);
    fillRect(thumbRc, thumbCol);

    if (IsThick(sb)) {
        Gdiplus::Graphics gfx(hdcMem);
        gfx.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

        COLORREF arrowCol = ThemeArrowColor();
        BYTE ar = (BYTE)MulDiv(GetRValue(arrowCol), alpha, 255);
        BYTE ag = (BYTE)MulDiv(GetGValue(arrowCol), alpha, 255);
        BYTE ab = (BYTE)MulDiv(GetBValue(arrowCol), alpha, 255);
        Gdiplus::Color gdipArrowCol(alpha, ar, ag, ab);

        Rect arrowTop = GetArrowTopRect(sb);
        Rect arrowBot = GetArrowBottomRect(sb);

        if (gThickArrows) {
            // filled triangles (like Windows Terminal)
            Gdiplus::SolidBrush br(gdipArrowCol);
            if (IsVert(sb)) {
                float sz = (float)arrowTop.dx / 3.0f;
                // up triangle
                float cx = (float)(arrowTop.x + arrowTop.dx / 2);
                float cy = (float)(arrowTop.y + arrowTop.dy / 2);
                Gdiplus::PointF upPts[3] = {
                    {cx, cy - sz * 0.7f},
                    {cx - sz, cy + sz * 0.7f},
                    {cx + sz, cy + sz * 0.7f},
                };
                gfx.FillPolygon(&br, upPts, 3);
                // down triangle
                cx = (float)(arrowBot.x + arrowBot.dx / 2);
                cy = (float)(arrowBot.y + arrowBot.dy / 2);
                Gdiplus::PointF downPts[3] = {
                    {cx - sz, cy - sz * 0.7f},
                    {cx + sz, cy - sz * 0.7f},
                    {cx, cy + sz * 0.7f},
                };
                gfx.FillPolygon(&br, downPts, 3);
            } else {
                float sz = (float)arrowTop.dy / 3.0f;
                // left triangle
                float cx = (float)(arrowTop.x + arrowTop.dx / 2);
                float cy = (float)(arrowTop.y + arrowTop.dy / 2);
                Gdiplus::PointF leftPts[3] = {
                    {cx - sz * 0.7f, cy},
                    {cx + sz * 0.7f, cy - sz},
                    {cx + sz * 0.7f, cy + sz},
                };
                gfx.FillPolygon(&br, leftPts, 3);
                // right triangle
                cx = (float)(arrowBot.x + arrowBot.dx / 2);
                cy = (float)(arrowBot.y + arrowBot.dy / 2);
                Gdiplus::PointF rightPts[3] = {
                    {cx - sz * 0.7f, cy - sz},
                    {cx - sz * 0.7f, cy + sz},
                    {cx + sz * 0.7f, cy},
                };
                gfx.FillPolygon(&br, rightPts, 3);
            }
        } else {
            // chevron lines
            Gdiplus::Pen pen(gdipArrowCol, 1.5f);
            pen.SetStartCap(Gdiplus::LineCapRound);
            pen.SetEndCap(Gdiplus::LineCapRound);
            pen.SetLineJoin(Gdiplus::LineJoinRound);
            int inset = IsVert(sb) ? arrowTop.dx / 5 : arrowTop.dy / 5;

            if (IsVert(sb)) {
                int sz = arrowTop.dx / 5;
                float cx = (float)(arrowTop.x + arrowTop.dx / 2);
                float cy = (float)(arrowTop.y + arrowTop.dy / 2) + (float)inset / 2;
                Gdiplus::PointF upPts[3] = {
                    {cx - sz, cy + sz / 2.0f},
                    {cx, cy - sz / 2.0f},
                    {cx + sz, cy + sz / 2.0f},
                };
                gfx.DrawLines(&pen, upPts, 3);

                cx = (float)(arrowBot.x + arrowBot.dx / 2);
                cy = (float)(arrowBot.y + arrowBot.dy / 2) - (float)inset / 2;
                Gdiplus::PointF downPts[3] = {
                    {cx - sz, cy - sz / 2.0f},
                    {cx, cy + sz / 2.0f},
                    {cx + sz, cy - sz / 2.0f},
                };
                gfx.DrawLines(&pen, downPts, 3);
            } else {
                int sz = arrowTop.dy / 5;
                float cx = (float)(arrowTop.x + arrowTop.dx / 2) + (float)inset / 2;
                float cy = (float)(arrowTop.y + arrowTop.dy / 2);
                Gdiplus::PointF leftPts[3] = {
                    {cx + sz / 2.0f, cy - sz},
                    {cx - sz / 2.0f, cy},
                    {cx + sz / 2.0f, cy + sz},
                };
                gfx.DrawLines(&pen, leftPts, 3);

                cx = (float)(arrowBot.x + arrowBot.dx / 2) - (float)inset / 2;
                cy = (float)(arrowBot.y + arrowBot.dy / 2);
                Gdiplus::PointF rightPts[3] = {
                    {cx - sz / 2.0f, cy - sz},
                    {cx + sz / 2.0f, cy},
                    {cx - sz / 2.0f, cy + sz},
                };
                gfx.DrawLines(&pen, rightPts, 3);
            }
        }
    }

    POINT ptSrc = {0, 0};
    SIZE szWnd = {w, h};
    POINT ptDst = {wrc.left, wrc.top};
    BLENDFUNCTION blend{};
    blend.BlendOp = AC_SRC_OVER;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat = AC_SRC_ALPHA;
    UpdateLayeredWindow(sb->hwnd, hdcScreen, &ptDst, &szWnd, hdcMem, &ptSrc, 0, &blend, ULW_ALPHA);

    SelectObject(hdcMem, hbmpOld);
    DeleteObject(hbmp);
    DeleteDC(hdcMem);
    ReleaseDC(nullptr, hdcScreen);
}

static void StepScrollbarHoverFade(OverlayScrollbar* sb) {
    sb->hoverAnimating = StepHoverFade(sb->hoverMix, sb->hoverTick, sb->mouseOverTrack || sb->isDragging);
    if (!sb->hoverAnimating) KillTimer(sb->hwnd, OverlayScrollbar::kTimerHoverFade);
    PaintScrollbar(sb);
}

// Fades the thumb color toward the current hover/drag state.
static void StartScrollbarHoverFade(OverlayScrollbar* sb) {
    if (sb->hoverAnimating || !sb->hwnd) return;
    sb->hoverAnimating = true;
    sb->hoverTick = GetTickCount() - kHoverFadeFrameMs;
    SetTimer(sb->hwnd, OverlayScrollbar::kTimerHoverFade, kHoverFadeFrameMs, nullptr);
    StepScrollbarHoverFade(sb);
}

static void ResetScrollbarHover(OverlayScrollbar* sb) {
    sb->mouseOverTrack = false;
    sb->hoverMix = 0.f;
    sb->hoverAnimating = false;
    if (sb->hwnd) KillTimer(sb->hwnd, OverlayScrollbar::kTimerHoverFade);
}

static void SetScrollbarTrackHover(OverlayScrollbar* sb, bool hot) {
    if (sb->mouseOverTrack == hot) return;
    sb->mouseOverTrack = hot;
    StartScrollbarHoverFade(sb);
}

// Make the layered window fully transparent without hiding it.
// ShowWindow(SW_HIDE) can steal activation from other windows (e.g. command palette).
static void MakeLayeredWindowTransparent(HWND hwnd) {
    BLENDFUNCTION blend{};
    blend.BlendOp = AC_SRC_OVER;
    blend.SourceConstantAlpha = 0;
    blend.AlphaFormat = AC_SRC_ALPHA;
    UpdateLayeredWindow(hwnd, nullptr, nullptr, nullptr, nullptr, nullptr, 0, &blend, ULW_ALPHA);
}

static void SetState(OverlayScrollbar* sb, State newState) {
    if (sb->state == newState) {
        return;
    }
    bool wasVisible = IsVisible(sb);
    sb->state = newState;
    bool nowVisible = IsVisible(sb);

    OverlayScrollbarUpdatePos(sb);
    if (nowVisible) {
        if (!wasVisible) {
            ShowWindow(sb->hwnd, SW_SHOWNOACTIVATE);
        }
        PaintScrollbar(sb);
    } else {
        // Make fully transparent instead of ShowWindow(SW_HIDE) because
        // SW_HIDE can trigger Z-order changes that hide other popups
        ResetScrollbarHover(sb);
        if (IsStandard(sb)) {
            ShowWindow(sb->hwnd, SW_HIDE);
            // Reveal the canvas background without changing its viewport. The
            // global edge tracker can reveal the hidden scrollbar again.
            InvalidateRect(sb->hwndOwner, nullptr, FALSE);
        } else
            MakeLayeredWindowTransparent(sb->hwnd);
    }

    KillTimer(sb->hwnd, OverlayScrollbar::kTimerAutoHide);
    if (newState == State::SmartThin) {
        SetTimer(sb->hwnd, OverlayScrollbar::kTimerAutoHide, sb->showAfterScrollMs, nullptr);
    }
    if (IsStandard(sb)) {
        for (auto* other : gAllScrollbars) {
            if (other != sb && other->hwndOwner == sb->hwndOwner && IsStandard(other)) {
                OverlayScrollbarUpdatePos(other);
                PaintScrollbar(other);
            }
        }
    }
}

static void ShowScrollbarWindow(OverlayScrollbar* sb, bool thick) {
    if (IsAutoHide(sb)) {
        SetState(sb, State::AlwaysThick);
        SetTimer(sb->hwnd, OverlayScrollbar::kTimerAutoHide, 1500, nullptr);
        return;
    }
    // Don't revert to thin while user is dragging the thumb
    if (sb->isDragging && !thick) {
        return;
    }
    if (sb->mode != OverlayScrollbar::Mode::Smart) {
        SetState(sb, State::AlwaysThick);
    } else {
        SetState(sb, thick ? State::SmartThick : State::SmartThin);
    }
}

static void HideScrollbarWindow(OverlayScrollbar* sb) {
    // Don't hide while user is dragging the thumb
    if (sb->isDragging) {
        return;
    }
    if (sb->mode != OverlayScrollbar::Mode::Smart && !IsAutoHide(sb)) {
        return; // never hide in Thick mode
    }
    SetState(sb, State::SmartInvisible);
}

// ---- Global mouse tracking ----

static void CALLBACK MouseTrackTimerProc(HWND, UINT, UINT_PTR, DWORD) {
    POINT pt;
    GetCursorPos(&pt);

    bool mouseMoved = (pt.x != gLastMousePos.x || pt.y != gLastMousePos.y);
    gLastMousePos = pt;

    HWND hwndForeground = GetForegroundWindow();

    for (auto* sb : gAllScrollbars) {
        if (IsAutoHide(sb)) {
            if (IsActive(sb) && IsWindowVisible(sb->hwndOwner)) {
                RECT owner{};
                GetWindowRect(sb->hwndOwner, &owner);
                if (PtInRect(&owner, pt) && DistToRect(pt, GetScrollbarScreenRect(sb)) <= DpiScale(sb->hwndOwner, 8))
                    ShowScrollbarWindow(sb, false);
            }
            continue;
        }
        if (IsStandard(sb)) continue; // child windows track hover locally
        if (!sb->hwnd || !sb->hwndOwner) {
            continue;
        }

        if (!IsActive(sb)) {
            continue;
        }

        // Only process scrollbars whose owner is in the active window hierarchy
        bool ownerActive = IsOrIsParentOf(hwndForeground, sb->hwndOwner);
        if (!ownerActive) {
            // If we were showing, hide
            if (IsVisible(sb)) {
                if (!sb->isDragging) {
                    HideScrollbarWindow(sb);
                }
            }
            continue;
        }

        // Check if mouse is over the owner window's client area
        RECT ownerRc;
        GetWindowRect(sb->hwndOwner, &ownerRc);
        bool overOwner = PtInRect(&ownerRc, pt);

        // Check distance to scrollbar area
        Rect sbRect = GetScrollbarScreenRect(sb);
        int dist = DistToRect(pt, sbRect);
        bool closeToScrollbar = (dist <= gThickVisibilityDistance);
        bool overScrollbar = (dist == 0);

        if (sb->isDragging) {
            // Don't change state while dragging
            continue;
        }

        if (gOverlayScrollbarSuppressThick) {
            continue;
        }

        if (overScrollbar) {
            // Mouse is over the scrollbar area - show thick
            if (!IsThick(sb)) {
                ShowScrollbarWindow(sb, true);
            }
            SetScrollbarTrackHover(sb, true);
            continue;
        }
        SetScrollbarTrackHover(sb, false);
        if (closeToScrollbar && overOwner) {
            // Near scrollbar and over owner - show thick
            if (!IsThick(sb)) {
                ShowScrollbarWindow(sb, true);
            }
        } else if (overOwner && mouseMoved) {
            // Mouse is over owner and moving, but not near scrollbar - show thin
            if (IsThick(sb)) {
                // Transition from thick to thin
                ShowScrollbarWindow(sb, false);
            } else if (sb->state != State::SmartThin) {
                ShowScrollbarWindow(sb, false);
            }
            // Reset the auto-hide timer since mouse is moving
            KillTimer(sb->hwnd, OverlayScrollbar::kTimerAutoHide);
            SetTimer(sb->hwnd, OverlayScrollbar::kTimerAutoHide, sb->hideAfterMouseStopMs, nullptr);
        } else if (IsThick(sb) && !overOwner) {
            // Mouse left the owner area while thick - transition to hidden
            HideScrollbarWindow(sb);
        }
        // If mouse is over owner but not moving, the existing auto-hide timer handles it
    }
}

static void StartMouseTracking() {
    if (gMouseTrackTimer) {
        return;
    }
    gLastMousePos = {-1, -1};
    gMouseTrackTimer = SetTimer(nullptr, kMouseTrackTimerID, kMouseTrackIntervalMs, MouseTrackTimerProc);
}

static void StopMouseTracking() {
    if (gMouseTrackTimer) {
        KillTimer(nullptr, gMouseTrackTimer);
        gMouseTrackTimer = 0;
    }
}

// ---- WndProc for scrollbar window (handles clicks, drag, wheel) ----

static LRESULT CALLBACK WndProcOverlayScrollbar(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    OverlayScrollbar* sb = (OverlayScrollbar*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!sb) {
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    switch (msg) {
        case WM_ERASEBKGND:
            if (IsStandard(sb)) return TRUE;
            break;
        case WM_PAINT:
            if (IsStandard(sb)) {
                PAINTSTRUCT ps{};
                HDC dc = BeginPaint(hwnd, &ps);
                PaintStandardScrollbar(sb, dc);
                EndPaint(hwnd, &ps);
                return 0;
            }
            break;
        case WM_PRINTCLIENT:
            if (IsStandard(sb)) {
                PaintStandardScrollbar(sb, (HDC)wp);
                return 0;
            }
            break;
        case WM_MOUSELEAVE:
            if (IsStandard(sb)) {
                SetScrollbarTrackHover(sb, false);
                return 0;
            }
            break;
        case WM_TIMER:
            if (wp == OverlayScrollbar::kTimerHoverFade) {
                StepScrollbarHoverFade(sb);
                return 0;
            }
            if (wp == OverlayScrollbar::kTimerAutoHide) {
                if (!sb->isDragging) {
                    HideScrollbarWindow(sb);
                }
                return 0;
            }
            if (wp == OverlayScrollbar::kTimerRepeatScroll) {
                if (sb->repeatScrollCode == 0 || (GetKeyState(VK_LBUTTON) & 0x8000) == 0) {
                    sb->repeatScrollCode = 0;
                    KillTimer(hwnd, OverlayScrollbar::kTimerRepeatScroll);
                    return 0;
                }
                SendScrollMsg(sb, ScrollMsgForType(sb), MAKEWPARAM(sb->repeatScrollCode, 0));
                if (sb->repeatIsInitial) {
                    // switch from initial delay to repeat rate
                    sb->repeatIsInitial = false;
                    UINT repeatMs = 0;
                    SystemParametersInfoW(SPI_GETKEYBOARDSPEED, 0, &repeatMs, 0);
                    // SPI_GETKEYBOARDSPEED returns 0-31, map to ~33-500ms (same as OS key repeat)
                    repeatMs = 400 - repeatMs * 12;
                    SetTimer(hwnd, OverlayScrollbar::kTimerRepeatScroll, repeatMs, nullptr);
                }
                return 0;
            }
            break;

        case WM_MOUSEMOVE: {
            int mx = GET_X_LPARAM(lp);
            int my = GET_Y_LPARAM(lp);
            if (IsStandard(sb)) {
                if (IsAutoHide(sb) && IsActive(sb)) ShowScrollbarWindow(sb, false);
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&track);
            }

            if (sb->isDragging) {
                int ptInTrack = IsVert(sb) ? my : mx;
                Rect track = GetTrackRect(sb);
                int range = sb->nMax - sb->nMin + 1;
                int thumbLen = MulDiv(IsVert(sb) ? track.dy : track.dx, (int)sb->nPage, range);
                int minThumb = DpiScale(sb->hwndOwner, kMinThumbSize);
                if (thumbLen < minThumb) {
                    thumbLen = minThumb;
                }
                int trackLen = IsVert(sb) ? track.dy : track.dx;
                thumbLen = std::min(thumbLen, trackLen);
                int scrollableTrack = trackLen - thumbLen;
                int scrollableRange = range - (int)sb->nPage;

                int dragDelta = ptInTrack - sb->dragStartY;
                int newPos = sb->dragStartPos;
                if (scrollableTrack > 0 && scrollableRange > 0) {
                    newPos = sb->dragStartPos + MulDiv(dragDelta, scrollableRange, scrollableTrack);
                }
                newPos = std::clamp(newPos, sb->nMin, sb->nMax - (int)sb->nPage + 1);
                sb->nTrackPos = newPos;
                PaintScrollbar(sb);
                SendScrollMsg(sb, ScrollMsgForType(sb), MAKEWPARAM(SB_THUMBTRACK, newPos));
                return 0;
            }

            if (IsStandard(sb) || IsThick(sb)) {
                SetScrollbarTrackHover(sb, true);
            }
            return 0;
        }

        case WM_LBUTTONDOWN: {
            int mx = GET_X_LPARAM(lp);
            int my = GET_Y_LPARAM(lp);
            if (IsAutoHide(sb) && IsActive(sb)) ShowScrollbarWindow(sb, false);
            SetCapture(hwnd);

            if (IsThick(sb) && !IsStandard(sb)) {
                Rect arrowTop = GetArrowTopRect(sb);
                Rect arrowBot = GetArrowBottomRect(sb);
                Point pt(mx, my);

                if (arrowTop.Contains(pt)) {
                    UINT code = IsVert(sb) ? SB_LINEUP : SB_LINELEFT;
                    SendScrollMsg(sb, ScrollMsgForType(sb), MAKEWPARAM(code, 0));
                    sb->repeatScrollCode = code;
                    sb->repeatIsInitial = true;
                    UINT delayMs = 0;
                    SystemParametersInfoW(SPI_GETKEYBOARDDELAY, 0, &delayMs, 0);
                    delayMs = 250 + delayMs * 250; // 0-3 maps to 250-1000ms
                    SetTimer(hwnd, OverlayScrollbar::kTimerRepeatScroll, delayMs, nullptr);
                    return 0;
                }
                if (arrowBot.Contains(pt)) {
                    UINT code = IsVert(sb) ? SB_LINEDOWN : SB_LINERIGHT;
                    SendScrollMsg(sb, ScrollMsgForType(sb), MAKEWPARAM(code, 0));
                    sb->repeatScrollCode = code;
                    sb->repeatIsInitial = true;
                    UINT delayMs = 0;
                    SystemParametersInfoW(SPI_GETKEYBOARDDELAY, 0, &delayMs, 0);
                    delayMs = 250 + delayMs * 250;
                    SetTimer(hwnd, OverlayScrollbar::kTimerRepeatScroll, delayMs, nullptr);
                    return 0;
                }
            }

            // Shift+click: jump thumb center to click position
            if (GetKeyState(VK_SHIFT) & 0x8000) {
                Rect track = GetTrackRect(sb);
                int range = sb->nMax - sb->nMin + 1;
                int trackLen = IsVert(sb) ? track.dy : track.dx;
                int thumbLen = MulDiv(trackLen, (int)sb->nPage, range);
                int minThumb = DpiScale(sb->hwndOwner, kMinThumbSize);
                if (thumbLen < minThumb) {
                    thumbLen = minThumb;
                }
                thumbLen = std::min(thumbLen, trackLen);
                int scrollableTrack = trackLen - thumbLen;
                int scrollableRange = range - (int)sb->nPage;
                int clickInTrack = (IsVert(sb) ? my : mx) - (IsVert(sb) ? track.y : track.x);
                int thumbOffset = clickInTrack - thumbLen / 2;
                thumbOffset = std::clamp(thumbOffset, 0, scrollableTrack);
                int newPos = sb->nMin;
                if (scrollableTrack > 0 && scrollableRange > 0) {
                    newPos = sb->nMin + MulDiv(thumbOffset, scrollableRange, scrollableTrack);
                }
                sb->nTrackPos = newPos;
                PaintScrollbar(sb);
                SendScrollMsg(sb, ScrollMsgForType(sb), MAKEWPARAM(SB_THUMBTRACK, newPos));
                ReleaseCapture();
                return 0;
            }

            Rect thumbRc = GetThumbRect(sb);
            Point pt(mx, my);
            if (thumbRc.Contains(pt)) {
                sb->isDragging = true;
                sb->dragStartY = IsVert(sb) ? my : mx;
                sb->dragStartPos = sb->nPos;
                sb->nTrackPos = sb->nPos;
                return 0;
            }

            Rect track = GetTrackRect(sb);
            if (track.Contains(pt)) {
                int clickPos = IsVert(sb) ? my : mx;
                int thumbMid = IsVert(sb) ? (thumbRc.y + thumbRc.dy / 2) : (thumbRc.x + thumbRc.dx / 2);
                UINT code;
                if (clickPos < thumbMid) {
                    code = IsVert(sb) ? SB_PAGEUP : SB_PAGELEFT;
                } else {
                    code = IsVert(sb) ? SB_PAGEDOWN : SB_PAGERIGHT;
                }
                SendScrollMsg(sb, ScrollMsgForType(sb), MAKEWPARAM(code, 0));
                sb->repeatScrollCode = code;
                sb->repeatIsInitial = true;
                UINT delayMs = 0;
                SystemParametersInfoW(SPI_GETKEYBOARDDELAY, 0, &delayMs, 0);
                delayMs = 250 + delayMs * 250;
                SetTimer(hwnd, OverlayScrollbar::kTimerRepeatScroll, delayMs, nullptr);
                return 0;
            }
            ReleaseCapture();
            return 0;
        }

        case WM_LBUTTONUP:
            if (sb->repeatScrollCode != 0) {
                sb->repeatScrollCode = 0;
                KillTimer(hwnd, OverlayScrollbar::kTimerRepeatScroll);
            }
            if (sb->isDragging) {
                sb->isDragging = false;
                sb->nPos = sb->nTrackPos;
                {
                    RECT rc{};
                    GetClientRect(hwnd, &rc);
                    POINT up{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                    sb->mouseOverTrack = PtInRect(&rc, up) != FALSE;
                }
                StartScrollbarHoverFade(sb);
                PaintScrollbar(sb);
                SendScrollMsg(sb, ScrollMsgForType(sb), MAKEWPARAM(SB_THUMBPOSITION, sb->nPos));
            }
            ReleaseCapture();
            if (IsAutoHide(sb) && IsActive(sb)) ShowScrollbarWindow(sb, false);
            return 0;

        case WM_CAPTURECHANGED:
            if (sb->repeatScrollCode != 0 && (HWND)lp != hwnd) {
                sb->repeatScrollCode = 0;
                KillTimer(hwnd, OverlayScrollbar::kTimerRepeatScroll);
            }
            if (sb->isDragging && (HWND)lp != hwnd) {
                sb->isDragging = false;
                StartScrollbarHoverFade(sb);
            }
            return 0;

        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL:
            SendMessageW(sb->hwndOwner, msg, wp, lp);
            return 0;

        case WM_MOUSEACTIVATE:
            return IsStandard(sb) ? MA_ACTIVATE : MA_NOACTIVATE;

        case WM_NCHITTEST: {
            // pass through rightmost 2px of vertical scrollbar for frame resize
            if (IsVert(sb)) {
                int x = GET_X_LPARAM(lp);
                RECT rc;
                GetWindowRect(hwnd, &rc);
                if ((rc.right - x) <= 2) {
                    return HTTRANSPARENT;
                }
            }
            // The rounded frame corner is a diagonal resize grab. Let that hit
            // reach the frame even when the overlay scrollbar covers the corner.
            if (sb && sb->hwndOwner) {
                HWND frame = GetAncestor(sb->hwndOwner, GA_ROOT);
                if (frame && !IsZoomed(frame)) {
                    int x = GET_X_LPARAM(lp);
                    int y = GET_Y_LPARAM(lp);
                    RECT wrc;
                    GetWindowRect(frame, &wrc);
                    int corner = FrameResizeCornerHitTest(frame);
                    bool onCorner = ((x - wrc.left) < corner || (wrc.right - x) <= corner) &&
                                    ((y - wrc.top) < corner || (wrc.bottom - y) <= corner);
                    if (onCorner) {
                        return HTTRANSPARENT;
                    }
                }
            }
            LRESULT def = DefWindowProcW(hwnd, msg, wp, lp);
            if (def == HTNOWHERE) {
                return HTCLIENT;
            }
            return def;
        }
    }

    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void RegisterScrollbarClass() {
    if (gScrollbarClassRegistered) {
        return;
    }
    WNDCLASSEXW wcex{};
    wcex.cbSize = sizeof(wcex);
    wcex.style = CS_HREDRAW | CS_VREDRAW;
    wcex.lpfnWndProc = WndProcOverlayScrollbar;
    wcex.hInstance = GetModuleHandleW(nullptr);
    wcex.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wcex.lpszClassName = OVERLAY_SCROLLBAR_CLASS;
    RegisterClassExW(&wcex);
    gScrollbarClassRegistered = true;
}

static HWND CreateScrollbarWindow(OverlayScrollbar* sb) {
    DWORD exStyle = IsStandard(sb) ? 0 : WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE;
    DWORD style = IsStandard(sb) ? WS_CHILD | WS_CLIPSIBLINGS : WS_POPUP;
    HWND parent = IsStandard(sb) ? sb->hwndOwner : GetAncestor(sb->hwndOwner, GA_ROOT);
    HWND hwnd = CreateWindowExW(exStyle, OVERLAY_SCROLLBAR_CLASS, nullptr, style, 0, 0, 1, 1, parent, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)sb);
    return hwnd;
}

OverlayScrollbar* OverlayScrollbarCreate(HWND hwndOwner, OverlayScrollbar::Type type, OverlayScrollbar::Mode mode) {
    RegisterScrollbarClass();

    auto* sb = new OverlayScrollbar();
    sb->hwndOwner = hwndOwner;
    sb->type = type;
    sb->mode = mode;
    sb->thinWidth = DpiScale(hwndOwner, 4);
    sb->thickWidth = DpiScale(hwndOwner, 16);
    int sysWidth = IsVert(sb) ? GetSystemMetrics(SM_CXVSCROLL) : GetSystemMetrics(SM_CYHSCROLL);
    if (sysWidth > 0) {
        sb->thickWidth = sysWidth;
    }
    sb->hwnd = CreateScrollbarWindow(sb);

    // Register for global mouse tracking
    gAllScrollbars.Append(sb);
    StartMouseTracking();

    return sb;
}

void OverlayScrollbarDestroy(OverlayScrollbar* sb) {
    if (!sb) {
        return;
    }

    // Unregister from global mouse tracking
    gAllScrollbars.Remove(sb);
    if (gAllScrollbars.IsEmpty()) {
        StopMouseTracking();
    }

    if (sb->hwnd) {
        KillTimer(sb->hwnd, OverlayScrollbar::kTimerAutoHide);
        DestroyWindow(sb->hwnd);
    }
    delete sb;
}

void OverlayScrollbarSetInfo(OverlayScrollbar* sb, const SCROLLINFO* si, bool redraw) {
    if (!sb) {
        return;
    }
    bool changed = false;
    if (si->fMask & SIF_RANGE) {
        if (sb->nMin != si->nMin || sb->nMax != si->nMax) {
            changed = true;
        }
        sb->nMin = si->nMin;
        sb->nMax = si->nMax;
    }
    if (si->fMask & SIF_PAGE) {
        if (sb->nPage != si->nPage) {
            changed = true;
        }
        sb->nPage = si->nPage;
    }
    if (si->fMask & SIF_POS) {
        if (sb->nPos != si->nPos) {
            changed = true;
        }
        sb->nPos = si->nPos;
    }

    // Match SetScrollInfo's range/page normalization without a native bar.
    int range = std::max(0, sb->nMax - sb->nMin + 1);
    uint page = std::min(sb->nPage, (uint)range);
    int pos = std::clamp(sb->nPos, sb->nMin, std::max(sb->nMin, sb->nMax - (int)std::max(1u, page) + 1));
    changed = changed || page != sb->nPage || pos != sb->nPos;
    sb->nPage = page;
    sb->nPos = pos;
    if (!sb->isDragging) sb->nTrackPos = pos;
    if (redraw && changed) {
        if (IsAutoHide(sb) && IsActive(sb)) {
            ShowScrollbarWindow(sb, false);
            PaintScrollbar(sb);
            return;
        }
        if (IsVisible(sb)) {
            PaintScrollbar(sb);
        } else {
            ShowScrollbarWindow(sb, false);
        }
    }
}

void OverlayScrollbarGetInfo(OverlayScrollbar* sb, SCROLLINFO* si) {
    if (!sb) {
        return;
    }
    if (si->fMask & SIF_RANGE) {
        si->nMin = sb->nMin;
        si->nMax = sb->nMax;
    }
    if (si->fMask & SIF_PAGE) {
        si->nPage = sb->nPage;
    }
    if (si->fMask & SIF_POS) {
        si->nPos = sb->nPos;
    }
    if (si->fMask & SIF_TRACKPOS) {
        si->nTrackPos = sb->nTrackPos;
    }
}

void OverlayScrollbarUpdatePos(OverlayScrollbar* sb) {
    if (!sb || !sb->hwnd || !sb->hwndOwner) {
        return;
    }

    RECT ownerRc;
    if (IsStandard(sb))
        GetClientRect(sb->hwndOwner, &ownerRc);
    else
        GetWindowRect(sb->hwndOwner, &ownerRc);

    int scrollW = ScaledWidth(sb, IsThick(sb));
    int x, y, w, h;

    // Check if the sibling scrollbar (other orientation, same owner) is thick
    bool siblingThick = false;
    for (auto* other : gAllScrollbars) {
        if (other != sb && other->hwndOwner == sb->hwndOwner && IsThick(other) && IsActive(other)) {
            siblingThick = true;
            break;
        }
    }
    int siblingInset = 0;
    if (IsThick(sb) && siblingThick) {
        siblingInset = scrollW;
    }

    if (sb->useTrackRect && sb->trackDx > 0 && sb->trackDy > 0) {
        int originX = IsStandard(sb) ? 0 : ownerRc.left;
        int originY = IsStandard(sb) ? 0 : ownerRc.top;
        if (IsVert(sb)) {
            x = originX + sb->trackX + sb->trackDx - scrollW;
            y = originY + sb->trackY;
            w = scrollW;
            h = sb->trackDy;
        } else {
            x = originX + sb->trackX;
            y = originY + sb->trackY + sb->trackDy - scrollW;
            w = sb->trackDx;
            h = scrollW;
        }
    } else if (IsVert(sb)) {
        x = ownerRc.right - scrollW;
        y = ownerRc.top;
        w = scrollW;
        h = ownerRc.bottom - ownerRc.top - (IsStandard(sb) ? 0 : siblingInset);
    } else {
        x = ownerRc.left;
        y = ownerRc.bottom - scrollW;
        w = ownerRc.right - ownerRc.left - siblingInset;
        h = scrollW;
    }

    LONG_PTR oldExStyle = GetWindowLongPtrW(sb->hwnd, GWL_EXSTYLE);
    LONG_PTR exStyle = oldExStyle;
    if (IsStandard(sb) || IsVisible(sb)) {
        exStyle &= ~WS_EX_TRANSPARENT;
    } else {
        exStyle |= WS_EX_TRANSPARENT;
    }
    if (exStyle != oldExStyle) {
        SetWindowLongPtrW(sb->hwnd, GWL_EXSTYLE, exStyle);
    }

    UINT swpFlags = SWP_NOACTIVATE;
    // re-show the window if the state says it should be visible
    // (RelayoutFrame hides overlay scrollbar windows with SW_HIDE
    // to prevent them from appearing at stale positions)
    if (IsVisible(sb) && !IsWindowVisible(sb->hwnd)) {
        swpFlags |= SWP_SHOWWINDOW;
    }
    // When not visible, don't change Z-order — HWND_TOP on an owned popup
    // brings the owner (frame) to the top too, which can hide other popups
    // like the command palette
    if (!IsVisible(sb)) {
        swpFlags |= SWP_NOZORDER;
    }
    RECT current{};
    GetWindowRect(sb->hwnd, &current);
    if (IsStandard(sb)) MapWindowPoints(HWND_DESKTOP, sb->hwndOwner, (POINT*)&current, 2);
    bool resized = current.right - current.left != w || current.bottom - current.top != h;
    if (current.left == x && current.top == y) swpFlags |= SWP_NOMOVE;
    if (!resized) swpFlags |= SWP_NOSIZE;
    // No compositor/window-position work for an unchanged hidden scrollbar.
    // WM_MOVE is sent for every step of an interactive frame drag.
    if ((swpFlags & (SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER)) == (SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER) &&
        !(swpFlags & SWP_SHOWWINDOW)) {
        return;
    }
    SetWindowPos(sb->hwnd, IsVisible(sb) ? HWND_TOP : nullptr, x, y, w, h, swpFlags);
    // A layered window retains the old bitmap after SetWindowPos. Refresh
    // the thumb for the new track dimensions before presenting stale pixels.
    if (resized && IsVisible(sb)) PaintScrollbar(sb);
}

// Hide the scrollbar window without stealing activation from other windows.
// Uses SWP_HIDEWINDOW | SWP_NOACTIVATE instead of ShowWindow(SW_HIDE).
void OverlayScrollbarHide(OverlayScrollbar* sb) {
    if (!sb || !sb->hwnd) {
        return;
    }
    SetWindowPos(sb->hwnd, nullptr, 0, 0, 0, 0,
                 SWP_HIDEWINDOW | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
}

void OverlayScrollbarShow(OverlayScrollbar* sb, bool show) {
    if (!sb) {
        return;
    }
    // skip if already in the desired visibility state
    if (show && IsActive(sb) && IsWindowVisible(sb->hwnd)) {
        return;
    }
    if (!show && !IsActive(sb)) {
        return;
    }
    if (show) {
        if (!IsActive(sb)) {
            ShowScrollbarWindow(sb, false);
        } else if (IsVisible(sb) && !IsWindowVisible(sb->hwnd)) {
            // re-show if window was temporarily hidden (e.g. during relayout)
            OverlayScrollbarUpdatePos(sb);
            ShowWindow(sb->hwnd, SW_SHOWNOACTIVATE);
            PaintScrollbar(sb);
        }
    } else {
        SetState(sb, State::Hidden);
    }
}

void OverlayScrollbarSetTrackRect(OverlayScrollbar* sb, int x, int y, int dx, int dy) {
    if (!sb) {
        return;
    }
    bool use = dx > 0 && dy > 0;
    if (sb->useTrackRect == use && sb->trackX == x && sb->trackY == y && sb->trackDx == dx && sb->trackDy == dy) {
        return;
    }
    sb->useTrackRect = use;
    sb->trackX = x;
    sb->trackY = y;
    sb->trackDx = dx;
    sb->trackDy = dy;
    OverlayScrollbarUpdatePos(sb);
}

void OverlayScrollbarSetMode(OverlayScrollbar* sb, OverlayScrollbar::Mode mode) {
    if (!sb || sb->mode == mode) {
        return;
    }
    bool recreate =
        IsStandard(sb) != (mode == OverlayScrollbar::Mode::Standard || mode == OverlayScrollbar::Mode::AutoHide);
    bool active = IsActive(sb);
    if (recreate) {
        if (GetCapture() == sb->hwnd) ReleaseCapture();
        DestroyWindow(sb->hwnd);
    }
    sb->mode = mode;
    if (recreate) {
        ResetScrollbarHover(sb);
        sb->hwnd = CreateScrollbarWindow(sb);
        sb->state = State::Hidden;
        if (active) ShowScrollbarWindow(sb, false);
        return;
    }
    if (!IsActive(sb)) {
        return;
    }
    // transition to the appropriate state for the new mode
    if (mode == OverlayScrollbar::Mode::AutoHide) {
        ShowScrollbarWindow(sb, false);
    } else if (mode != OverlayScrollbar::Mode::Smart) {
        SetState(sb, State::AlwaysThick);
    } else {
        // Smart mode: start as thin, will auto-hide
        SetState(sb, State::SmartThin);
    }
}

void OverlayScrollbarRedraw(OverlayScrollbar* sb) {
    if (!sb || (!IsVisible(sb) && !(IsAutoHide(sb) && IsActive(sb)))) {
        return;
    }
    PaintScrollbar(sb);
}

bool IsOverlayScrollbarVisible(OverlayScrollbar* sb) {
    return sb && IsVisible(sb);
}

bool IsOverlayScrollbarActive(OverlayScrollbar* sb) {
    return sb && IsActive(sb);
}

// Unlike the canvas overlay, sidebar scrollbars are ordinary opaque children.
// WS_CLIPSIBLINGS excludes their complete rectangle from native painting, so
// there is no alpha blend or second thumb visible underneath.
static constexpr WCHAR kSidebarScrollbarProp[] = L"SumatraSidebarScrollbar";
static constexpr UINT_PTR kSidebarScrollbarSubclass = 0x534253;
static bool SidebarScrollbarIsChildOfHost(HWND hwnd) {
    WCHAR cls[32]{};
    GetClassNameW(hwnd, cls, dimof(cls));
    return (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_POPUP) || str::EqI(cls, L"SumatraTocTree");
}
struct SidebarScrollbar {
    HWND host = nullptr;
    HWND hwnd = nullptr;
    SCROLLINFO info{};
    COLORREF bg = CLR_INVALID;
    bool syncing = false;
    bool redrawDisabled = false;
    bool standalone = false;
    bool dragging = false;
    bool hot = false;
    float hoverMix = 0.f;
    DWORD hoverTick = 0;
    bool hoverAnimating = false;
    int anchor = 0;
    int anchorPos = 0;
    int trackPos = 0;
    UINT repeat = SB_ENDSCROLL;
    int clientWidth = 0;
};

static RECT SidebarThumbRect(SidebarScrollbar* sb) {
    RECT rc{};
    GetClientRect(sb->hwnd, &rc);
    int range = std::max(1, sb->info.nMax - sb->info.nMin + 1);
    int length = std::clamp(MulDiv(rc.bottom, sb->info.nPage, range), std::min((int)rc.bottom, DpiScale(sb->host, 24)),
                            (int)rc.bottom);
    int maxPos = std::max(1, range - (int)sb->info.nPage);
    int pos = sb->dragging ? sb->trackPos : sb->info.nPos;
    int top = MulDiv(std::clamp(pos - sb->info.nMin, 0, maxPos), rc.bottom - length, maxPos);
    int width = std::min((int)rc.right, DpiScale(sb->host, 4));
    int left = (rc.right - width) / 2;
    return {left, top, left + width, top + length};
}

static constexpr UINT_PTR kSidebarTimerHoverFade = 3;

static void StepSidebarHoverFade(SidebarScrollbar* sb) {
    sb->hoverAnimating = StepHoverFade(sb->hoverMix, sb->hoverTick, sb->hot || sb->dragging);
    if (!sb->hoverAnimating) KillTimer(sb->hwnd, kSidebarTimerHoverFade);
    InvalidateRect(sb->hwnd, nullptr, FALSE);
}

static void StartSidebarHoverFade(SidebarScrollbar* sb) {
    if (sb->hoverAnimating || !sb->hwnd) return;
    sb->hoverAnimating = true;
    sb->hoverTick = GetTickCount() - kHoverFadeFrameMs;
    SetTimer(sb->hwnd, kSidebarTimerHoverFade, kHoverFadeFrameMs, nullptr);
    StepSidebarHoverFade(sb);
}

static void SidebarSetHover(SidebarScrollbar* sb, bool hot) {
    if (sb->hot == hot) return;
    sb->hot = hot;
    StartSidebarHoverFade(sb);
}

bool SidebarScrollbarTrackPosition(HWND host, int* pos) {
    auto* sb = (SidebarScrollbar*)GetPropW(host, kSidebarScrollbarProp);
    if (!sb || !sb->dragging) return false;
    *pos = sb->trackPos;
    return true;
}

void SidebarScrollbarCancelTracking(HWND host) {
    auto* sb = (SidebarScrollbar*)GetPropW(host, kSidebarScrollbarProp);
    if (sb && GetCapture() == sb->hwnd) ReleaseCapture();
}

static void SidebarSendScroll(SidebarScrollbar* sb, UINT code) {
    if (sb->standalone) {
        SendMessageW(GetParent(sb->hwnd), WM_VSCROLL, MAKEWPARAM(code, sb->trackPos), (LPARAM)sb->hwnd);
        InvalidateRect(sb->hwnd, nullptr, FALSE);
        return;
    }
    SendMessageW(sb->host, WM_VSCROLL, MAKEWPARAM(code, sb->trackPos), 0);
    SidebarScrollbarSync(sb->host);
}

static LRESULT CALLBACK SidebarScrollbarProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* sb = (SidebarScrollbar*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        sb = (SidebarScrollbar*)((CREATESTRUCTW*)lp)->lpCreateParams;
        sb->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)sb);
    }
    if (!sb) return DefWindowProcW(hwnd, msg, wp, lp);
    if (msg == WM_MOUSEWHEEL) return SendMessageW(sb->standalone ? GetParent(hwnd) : sb->host, msg, wp, lp);
    switch (msg) {
        case WM_ERASEBKGND:
            return TRUE;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            COLORREF trackBg = ThemeSidebarBackgroundColor();
            if (HANDLE custom = GetPropW(sb->host, L"SumatraScrollTrackBg")) {
                trackBg = (COLORREF)((ULONG_PTR)custom - 1);
            } else if (GetPropW(sb->host, L"SumatraComboOwner")) {
                trackBg = ThemeWindowControlBackgroundColor();
            }
            HBRUSH bg = CreateSolidBrush(trackBg);
            FillRect(dc, &rc, bg);
            DeleteObject(bg);
            RECT thumb = SidebarThumbRect(sb);
            COLORREF rest = ScrollbarThumbColor(trackBg, false, 95);
            COLORREF hover = ScrollbarThumbColor(trackBg, true, 125);
            HBRUSH brush = CreateSolidBrush(LerpColor(rest, hover, sb->hoverMix));
            HGDIOBJ oldBrush = SelectObject(dc, brush);
            HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
            RoundRect(dc, thumb.left, thumb.top, thumb.right, thumb.bottom, thumb.right - thumb.left,
                      thumb.right - thumb.left);
            SelectObject(dc, oldPen);
            SelectObject(dc, oldBrush);
            DeleteObject(brush);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            SetCapture(hwnd);
            RECT thumb = SidebarThumbRect(sb);
            int y = GET_Y_LPARAM(lp);
            if (y >= thumb.top && y < thumb.bottom) {
                sb->dragging = true;
                sb->anchor = y;
                sb->anchorPos = sb->info.nPos;
                sb->trackPos = sb->info.nPos;
            } else {
                sb->repeat = y < thumb.top ? SB_PAGEUP : SB_PAGEDOWN;
                SidebarSendScroll(sb, sb->repeat);
                SetTimer(hwnd, 2, 350, nullptr);
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!sb->hot) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
                SidebarSetHover(sb, true);
            }
            if (sb->dragging) {
                RECT rc{}, thumb = SidebarThumbRect(sb);
                GetClientRect(hwnd, &rc);
                int travel = rc.bottom - (thumb.bottom - thumb.top);
                int maxPos = std::max(sb->info.nMin, sb->info.nMax - (int)sb->info.nPage + 1);
                sb->trackPos = std::clamp(
                    sb->anchorPos + MulDiv(GET_Y_LPARAM(lp) - sb->anchor, maxPos - sb->info.nMin, std::max(1, travel)),
                    sb->info.nMin, maxPos);
                SidebarSendScroll(sb, SB_THUMBTRACK);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP:
            if (sb->dragging) SidebarSendScroll(sb, SB_THUMBPOSITION);
            ReleaseCapture();
            return 0;
        case WM_CAPTURECHANGED:
            sb->dragging = false;
            sb->repeat = SB_ENDSCROLL;
            KillTimer(hwnd, 2);
            SidebarSendScroll(sb, SB_ENDSCROLL);
            StartSidebarHoverFade(sb);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_CANCELMODE:
            if (GetCapture() == hwnd) ReleaseCapture();
            return 0;
        case WM_MOUSELEAVE:
            SidebarSetHover(sb, false);
            return 0;
        case WM_MOUSEWHEEL:
            return SendMessageW(sb->host, msg, wp, lp);
        case WM_TIMER:
            if (wp == 2 && sb->repeat != SB_ENDSCROLL) {
                POINT pt{};
                GetCursorPos(&pt);
                ScreenToClient(hwnd, &pt);
                RECT thumb = SidebarThumbRect(sb);
                if ((sb->repeat == SB_PAGEUP && pt.y < thumb.top) ||
                    (sb->repeat == SB_PAGEDOWN && pt.y >= thumb.bottom))
                    SidebarSendScroll(sb, sb->repeat);
                SetTimer(hwnd, 2, 60, nullptr);
            } else if (wp == 1)
                SidebarScrollbarSync(sb->host);
            else if (wp == kSidebarTimerHoverFade)
                StepSidebarHoverFade(sb);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static LRESULT CALLBACK SidebarScrollbarHostProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    auto* sb = (SidebarScrollbar*)data;
    if (msg == WM_SETREDRAW) sb->redrawDisabled = !wp;
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, SidebarScrollbarHostProc, kSidebarScrollbarSubclass);
        RemovePropW(hwnd, kSidebarScrollbarProp);
        DestroyWindow(sb->hwnd);
        delete sb;
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
    LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
    // Custom hosts publish their range explicitly. Only geometry/visibility
    // changes need observation here; no native painting or tree messages.
    if (msg == WM_SIZE || msg == WM_WINDOWPOSCHANGED || msg == WM_SHOWWINDOW || msg == WM_THEMECHANGED)
        SidebarScrollbarSync(hwnd);
    return result;
}

void SidebarScrollbarSync(HWND host) {
    if (!host) return;
    WCHAR hostClass[32]{};
    GetClassNameW(host, hostClass, dimof(hostClass));
    if (str::Eq(hostClass, L"SumatraScrollbar")) {
        InvalidateRect(host, nullptr, FALSE);
        return;
    }
    auto* sb = (SidebarScrollbar*)GetPropW(host, kSidebarScrollbarProp);
    if (!sb) {
        static ATOM atom = 0;
        if (!atom) {
            WNDCLASSW cls{};
            cls.lpfnWndProc = SidebarScrollbarProc;
            cls.hInstance = GetModuleHandleW(nullptr);
            cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            cls.lpszClassName = L"SumatraSidebarScrollbar";
            atom = RegisterClassW(&cls);
        }
        if (!atom) return;
        sb = new SidebarScrollbar();
        sb->host = host;
        HWND scrollParent = SidebarScrollbarIsChildOfHost(host) ? host : GetParent(host);
        if (scrollParent == host) {
            SetWindowLongPtrW(host, GWL_STYLE, GetWindowLongPtrW(host, GWL_STYLE) | WS_CLIPCHILDREN);
        }
        sb->hwnd =
            CreateWindowExW(WS_EX_NOINHERITLAYOUT, L"SumatraSidebarScrollbar", nullptr, WS_CHILD | WS_CLIPSIBLINGS, 0,
                            0, 0, 0, scrollParent, nullptr, GetModuleHandleW(nullptr), sb);
        if (!sb->hwnd) {
            delete sb;
            return;
        }
        SetPropW(host, kSidebarScrollbarProp, sb);
        SetWindowSubclass(host, SidebarScrollbarHostProc, kSidebarScrollbarSubclass, (DWORD_PTR)sb);
        SetWindowLongPtrW(host, GWL_STYLE, GetWindowLongPtrW(host, GWL_STYLE) | WS_CLIPSIBLINGS);
        SetTimer(sb->hwnd, 1, 100, nullptr);
    }
    if (sb->syncing || sb->redrawDisabled) return;
    sb->syncing = true;
    SCROLLINFO info{sizeof(info), SIF_ALL};
    SCROLLBARINFO bar{};
    bar.cbSize = sizeof(bar);
    bool visible;
    if (sb->clientWidth) {
        info = sb->info;
        // Use the part of the host the parent actually shows. A child taller
        // than the sidebar otherwise puts the bar past the bottom edge.
        // A popup host is placed outside its owner, so clipping it to the
        // owner would leave the bar covering only the overlapping part.
        GetClientRect(host, &bar.rcScrollBar);
        bool popupHost = (GetWindowLongPtrW(host, GWL_STYLE) & WS_POPUP) != 0;
        HWND clipParent = popupHost ? nullptr : GetParent(host);
        if (clipParent) {
            RECT parentRc{};
            GetClientRect(clipParent, &parentRc);
            MapWindowPoints(clipParent, host, (LPPOINT)&parentRc, 2);
            RECT shown{};
            if (IntersectRect(&shown, &bar.rcScrollBar, &parentRc)) {
                bar.rcScrollBar = shown;
            }
        }
        bar.rcScrollBar.left = std::max(bar.rcScrollBar.left, bar.rcScrollBar.right - sb->clientWidth);
        visible = IsWindowVisible(host) && info.nMax - info.nMin + 1 > (int)info.nPage;
    } else {
        visible = false;
    }
    HWND parent = SidebarScrollbarIsChildOfHost(host) ? host : GetParent(host);
    if (GetParent(sb->hwnd) != parent) SetParent(sb->hwnd, parent);
    if (visible) {
        RECT rc = bar.rcScrollBar;
        if (parent != host) MapWindowPoints(host, parent, (POINT*)&rc, 2);
        RECT old{};
        GetWindowRect(sb->hwnd, &old);
        MapWindowPoints(HWND_DESKTOP, parent, (POINT*)&old, 2);
        if (!EqualRect(&rc, &old) || !(GetWindowLongPtrW(sb->hwnd, GWL_STYLE) & WS_VISIBLE) ||
            GetWindow(sb->hwnd, GW_HWNDPREV)) {
            // A live sidebar drag repaints the whole sidebar in one pass; an
            // immediate erase here would show a half-updated frame.
            bool liveDrag = IsSidebarSplitterLiveDrag();
            UINT flags = SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOCOPYBITS | (liveDrag ? SWP_NOREDRAW : 0);
            SetWindowPos(sb->hwnd, HWND_TOP, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, flags);
            if (liveDrag) InvalidateRect(sb->hwnd, nullptr, FALSE);
        }
    } else if (GetWindowLongPtrW(sb->hwnd, GWL_STYLE) & WS_VISIBLE)
        ShowWindow(sb->hwnd, SW_HIDE);
    COLORREF bg = ThemeSidebarBackgroundColor();
    bool changed = info.nMin != sb->info.nMin || info.nMax != sb->info.nMax || info.nPage != sb->info.nPage ||
                   info.nPos != sb->info.nPos || bg != sb->bg;
    sb->info = info;
    sb->bg = bg;
    if (visible && changed) InvalidateRect(sb->hwnd, nullptr, FALSE);
    sb->syncing = false;
}

void SidebarScrollbarSetInfo(HWND host, const SCROLLINFO& info, int width) {
    auto* sb = (SidebarScrollbar*)GetPropW(host, kSidebarScrollbarProp);
    if (!sb) {
        SidebarScrollbarSync(host);
        sb = (SidebarScrollbar*)GetPropW(host, kSidebarScrollbarProp);
    }
    if (!sb) return;
    bool changed = sb->info.nMin != info.nMin || sb->info.nMax != info.nMax || sb->info.nPage != info.nPage ||
                   sb->info.nPos != info.nPos;
    sb->clientWidth = width;
    sb->info = info;
    SidebarScrollbarSync(host);
    if (changed) InvalidateRect(sb->hwnd, nullptr, FALSE);
}

static LRESULT CALLBACK StandaloneScrollbarProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* sb = (SidebarScrollbar*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        sb = new SidebarScrollbar();
        sb->hwnd = hwnd;
        sb->host = hwnd;
        sb->standalone = true;
        sb->info.cbSize = sizeof(SCROLLINFO);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)sb);
        return TRUE;
    }
    if (!sb) return DefWindowProcW(hwnd, msg, wp, lp);
    if (msg == SBM_SETSCROLLINFO) {
        const auto* info = (const SCROLLINFO*)lp;
        if (!info) return 0;
        if (info->fMask & SIF_RANGE) {
            sb->info.nMin = info->nMin;
            sb->info.nMax = info->nMax;
        }
        if (info->fMask & SIF_PAGE) sb->info.nPage = info->nPage;
        if (info->fMask & SIF_POS) sb->info.nPos = info->nPos;
        sb->info.nMax = std::max(sb->info.nMin, sb->info.nMax);
        int range = sb->info.nMax - sb->info.nMin + 1;
        sb->info.nPage = std::min(sb->info.nPage, (UINT)range);
        int maxPos = std::max(sb->info.nMin, sb->info.nMax - (int)sb->info.nPage + 1);
        sb->info.nPos = std::clamp(sb->info.nPos, sb->info.nMin, maxPos);
        if (!sb->dragging) sb->trackPos = sb->info.nPos;
        if (wp) InvalidateRect(hwnd, nullptr, FALSE);
        return sb->info.nPos;
    }
    if (msg == SBM_GETSCROLLINFO) {
        auto* info = (SCROLLINFO*)lp;
        if (!info) return FALSE;
        if (info->fMask & SIF_RANGE) {
            info->nMin = sb->info.nMin;
            info->nMax = sb->info.nMax;
        }
        if (info->fMask & SIF_PAGE) info->nPage = sb->info.nPage;
        if (info->fMask & SIF_POS) info->nPos = sb->info.nPos;
        if (info->fMask & SIF_TRACKPOS) info->nTrackPos = sb->dragging ? sb->trackPos : sb->info.nPos;
        return TRUE;
    }
    if (msg == SBM_GETPOS) return sb->info.nPos;
    if (msg == SBM_SETPOS) {
        int previous = sb->info.nPos;
        SCROLLINFO info{sizeof(info), SIF_POS};
        info.nPos = (int)wp;
        SendMessageW(hwnd, SBM_SETSCROLLINFO, lp, (LPARAM)&info);
        return previous;
    }
    if (msg == SBM_SETRANGE || msg == SBM_SETRANGEREDRAW) {
        SCROLLINFO info{sizeof(info), SIF_RANGE};
        info.nMin = (int)wp;
        info.nMax = (int)lp;
        return SendMessageW(hwnd, SBM_SETSCROLLINFO, msg == SBM_SETRANGEREDRAW, (LPARAM)&info);
    }
    if (msg == SBM_GETRANGE) {
        if (wp) *(int*)wp = sb->info.nMin;
        if (lp) *(int*)lp = sb->info.nMax;
        return 0;
    }
    if (msg == WM_SIZE || msg == WM_THEMECHANGED) {
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        delete sb;
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    return SidebarScrollbarProc(hwnd, msg, wp, lp);
}

const WCHAR* RegisterCustomScrollbar() {
    static ATOM atom = 0;
    if (!atom) {
        WNDCLASSW cls{};
        cls.lpfnWndProc = StandaloneScrollbarProc;
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.lpszClassName = L"SumatraScrollbar";
        atom = RegisterClassW(&cls);
    }
    return atom ? L"SumatraScrollbar" : nullptr;
}

static constexpr WCHAR kTextScrollbarState[] = L"SumatraTextScrollbar";
static constexpr UINT_PTR kTextScrollbarSubclass = 0x545342;
struct TextScrollbarState {
    HWND hwnd = nullptr;
    bool rich = false;
    bool updating = false;
    int contentHeight = -1;
    int viewportHeight = -1;
    int width = 0;
    int height = 0;
    int wheel = 0;
};

// MeasureRichHeight / EM_FORMATRANGE misses RichEdit's multiple line spacing,
// list indents and the narrower rect reserved for this bar. The wheel then
// stops while the caret can still move. The live line positions are the
// height the control itself is using.
static int RichEditDocumentHeight(HWND hwnd) {
    GETTEXTLENGTHEX length{GTL_NUMCHARS | GTL_PRECISE, 1200};
    int chars = (int)SendMessageW(hwnd, EM_GETTEXTLENGTHEX, (WPARAM)&length, 0);
    if (chars <= 0) {
        return 0;
    }
    int lines = (int)SendMessageW(hwnd, EM_GETLINECOUNT, 0, 0);
    if (lines < 1) {
        return 0;
    }
    int last = lines - 1;
    int cp = (int)SendMessageW(hwnd, EM_LINEINDEX, (WPARAM)last, 0);
    if (cp < 0) {
        cp = chars - 1;
    }
    // Off-screen lines are negative. A sentinel outside any client coordinate
    // marks a position the control did not fill in.
    constexpr LONG kMissing = LONG_MIN;
    POINTL top{kMissing, kMissing};
    SendMessageW(hwnd, EM_POSFROMCHAR, (WPARAM)&top, (LPARAM)cp);
    POINTL end{kMissing, kMissing};
    SendMessageW(hwnd, EM_POSFROMCHAR, (WPARAM)&end, (LPARAM)chars);
    bool gotTop = top.y != kMissing;
    bool gotEnd = end.y != kMissing;
    if (!gotTop && !gotEnd) {
        return 0;
    }
    HDC dc = GetDC(hwnd);
    HFONT font = (HFONT)SendMessageW(hwnd, WM_GETFONT, 0, 0);
    HGDIOBJ old = font ? SelectObject(dc, font) : nullptr;
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc, &metrics);
    if (old) {
        SelectObject(dc, old);
    }
    ReleaseDC(hwnd, dc);
    int fontLine = std::max(1, (int)metrics.tmHeight + (int)metrics.tmExternalLeading);
    int pitch = fontLine + fontLine / 6;
    if (gotTop && last > 0) {
        int prevCp = (int)SendMessageW(hwnd, EM_LINEINDEX, (WPARAM)(last - 1), 0);
        POINTL prev{kMissing, kMissing};
        SendMessageW(hwnd, EM_POSFROMCHAR, (WPARAM)&prev, (LPARAM)prevCp);
        int delta = top.y - prev.y;
        if (prev.y != kMissing && delta > fontLine / 2 && delta < fontLine * 3) {
            pitch = delta;
        }
    }
    POINT scroll{};
    SendMessageW(hwnd, EM_GETSCROLLPOS, 0, (LPARAM)&scroll);
    int anchor = gotTop ? top.y : end.y;
    if (gotEnd && end.y > anchor) {
        anchor = end.y;
    }
    return std::max(0, (int)scroll.y + (int)anchor + pitch);
}

static void SetTextScrollbarFormatRect(HWND hwnd, int right, int bottom) {
    RECT text{};
    SendMessageW(hwnd, EM_GETRECT, 0, (LPARAM)&text);
    if (text.right == right && text.bottom == bottom) {
        return;
    }
    text.right = std::max((int)text.left + 1, right);
    text.bottom = bottom;
    SendMessageW(hwnd, EM_SETRECTNP, 0, (LPARAM)&text);
}

static void SyncTextScrollbar(TextScrollbarState* s) {
    if (s->updating) return;
    s->updating = true;
    Rect client = ClientRect(s->hwnd);
    HDC dc = GetDC(s->hwnd);
    HFONT font = (HFONT)SendMessageW(s->hwnd, WM_GETFONT, 0, 0);
    HGDIOBJ old = font ? SelectObject(dc, font) : nullptr;
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc, &metrics);
    if (old) SelectObject(dc, old);
    ReleaseDC(s->hwnd, dc);
    int lineHeight = std::max(1, (int)metrics.tmHeight);
    int bar = DpiScale(s->hwnd, 16);
    // Reserve the gutter only when the text does not fit at the full width.
    // Narrowing first can wrap a line that already fit and then show a bar
    // for text that had room.
    if (client.dx > 0 && client.dy > 0) {
        SetTextScrollbarFormatRect(s->hwnd, client.dx, client.dy);
    }
    int lines = std::max(1, (int)SendMessageW(s->hwnd, EM_GETLINECOUNT, 0, 0));
    bool needsScroll = false;
    if (s->rich) {
        int total = s->contentHeight >= 0 ? s->contentHeight : lines * lineHeight;
        int live = RichEditDocumentHeight(s->hwnd);
        if (live > total) {
            total = live;
        }
        int page = s->viewportHeight >= 0 ? s->viewportHeight : client.dy;
        needsScroll = total > page;
    } else {
        needsScroll = lines > std::max(1, client.dy / lineHeight);
    }
    if (needsScroll && client.dx > bar && client.dy > 0) {
        SetTextScrollbarFormatRect(s->hwnd, client.dx - bar, client.dy);
        lines = std::max(1, (int)SendMessageW(s->hwnd, EM_GETLINECOUNT, 0, 0));
    }
    s->width = client.dx;
    s->height = client.dy;
    SCROLLINFO info{sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS};
    if (s->rich) {
        POINT pos{};
        SendMessageW(s->hwnd, EM_GETSCROLLPOS, 0, (LPARAM)&pos);
        int total = s->contentHeight >= 0 ? s->contentHeight : lines * lineHeight;
        int live = RichEditDocumentHeight(s->hwnd);
        if (live > total) {
            total = live;
        }
        int page = s->viewportHeight >= 0 ? s->viewportHeight : client.dy;
        info.nMax = std::max(0, total - 1);
        info.nPage = std::max(1, page);
        info.nPos = pos.y;
    } else {
        info.nMax = lines - 1;
        info.nPage = std::max(1, client.dy / lineHeight);
        info.nPos = (int)SendMessageW(s->hwnd, EM_GETFIRSTVISIBLELINE, 0, 0);
    }
    SidebarScrollbarSetInfo(s->hwnd, info, bar);
    s->updating = false;
}

static LRESULT CALLBACK TextScrollbarProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto* s = (TextScrollbarState*)data;
    if (msg == WM_NCDESTROY) {
        RemovePropW(hwnd, kTextScrollbarState);
        RemoveWindowSubclass(hwnd, TextScrollbarProc, id);
        delete s;
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
    if (!s->updating && (msg == WM_VSCROLL || msg == WM_MOUSEWHEEL)) {
        auto* bar = (SidebarScrollbar*)GetPropW(hwnd, kSidebarScrollbarProp);
        if (bar) {
            int pos = bar->info.nPos;
            int line = 1;
            if (s->rich) {
                HDC dc = GetDC(hwnd);
                HFONT font = (HFONT)SendMessageW(hwnd, WM_GETFONT, 0, 0);
                HGDIOBJ old = font ? SelectObject(dc, font) : nullptr;
                TEXTMETRICW metrics{};
                GetTextMetricsW(dc, &metrics);
                if (old) SelectObject(dc, old);
                ReleaseDC(hwnd, dc);
                line = std::max(1, (int)metrics.tmHeight);
            }
            if (msg == WM_MOUSEWHEEL) {
                s->wheel += GET_WHEEL_DELTA_WPARAM(wp);
                int steps = s->wheel / WHEEL_DELTA;
                s->wheel %= WHEEL_DELTA;
                UINT lines = 3;
                SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
                pos -= steps * (lines == WHEEL_PAGESCROLL ? (int)bar->info.nPage : (int)lines * line);
            } else {
                switch (LOWORD(wp)) {
                    case SB_LINEUP:
                        pos -= line;
                        break;
                    case SB_LINEDOWN:
                        pos += line;
                        break;
                    case SB_PAGEUP:
                        pos -= (int)bar->info.nPage;
                        break;
                    case SB_PAGEDOWN:
                        pos += (int)bar->info.nPage;
                        break;
                    case SB_TOP:
                        pos = 0;
                        break;
                    case SB_BOTTOM:
                        pos = bar->info.nMax;
                        break;
                    case SB_THUMBTRACK:
                    case SB_THUMBPOSITION:
                        if (!SidebarScrollbarTrackPosition(hwnd, &pos)) pos = HIWORD(wp);
                        break;
                }
            }
            pos = std::clamp(pos, 0, std::max(0, bar->info.nMax - (int)bar->info.nPage + 1));
            s->updating = true;
            if (s->rich) {
                POINT point{};
                SendMessageW(hwnd, EM_GETSCROLLPOS, 0, (LPARAM)&point);
                point.y = pos;
                SendMessageW(hwnd, EM_SETSCROLLPOS, 0, (LPARAM)&point);
            } else {
                int first = (int)SendMessageW(hwnd, EM_GETFIRSTVISIBLELINE, 0, 0);
                SendMessageW(hwnd, EM_LINESCROLL, 0, pos - first);
            }
            s->updating = false;
            SyncTextScrollbar(s);
            return 0;
        }
    }
    LRESULT result = DefSubclassProc(hwnd, msg, wp, lp);
    if (IsWindow(hwnd) && GetPropW(hwnd, kTextScrollbarState) == s &&
        (msg == WM_SIZE || msg == WM_SHOWWINDOW || msg == WM_KEYDOWN || msg == WM_CHAR || msg == WM_SETTEXT ||
         msg == WM_PASTE || msg == WM_CUT || msg == WM_CLEAR || msg == WM_LBUTTONUP || msg == WM_IME_COMPOSITION ||
         msg == EM_REPLACESEL || msg == EM_STREAMIN || msg == EM_SETTEXTEX || (msg == WM_SETREDRAW && wp) ||
         msg == EM_SCROLLCARET || msg == EM_LINESCROLL || msg == EM_SETSCROLLPOS || msg == EM_SETRECT ||
         msg == EM_SETRECTNP || msg == WM_SETFONT))
        SyncTextScrollbar(s);
    return result;
}

void TextScrollbarSetTrackColor(HWND edit, COLORREF bg) {
    if (!edit) {
        return;
    }
    SetPropW(edit, L"SumatraScrollTrackBg", (HANDLE)(ULONG_PTR)(bg + 1));
    auto* bar = (SidebarScrollbar*)GetPropW(edit, kSidebarScrollbarProp);
    if (bar && bar->hwnd) {
        InvalidateRect(bar->hwnd, nullptr, FALSE);
    }
}

void UpdateTextScrollbar(HWND edit, int contentHeight, int viewportHeight) {
    if (!edit) return;
    auto* s = (TextScrollbarState*)GetPropW(edit, kTextScrollbarState);
    if (!s) {
        if (!(GetWindowLongPtrW(edit, GWL_STYLE) & ES_MULTILINE)) return;
        s = new TextScrollbarState();
        s->hwnd = edit;
        WCHAR cls[64]{};
        GetClassNameW(edit, cls, dimof(cls));
        s->rich = !str::EqI(cls, L"Edit");
        SetPropW(edit, kTextScrollbarState, s);
        SetWindowSubclass(edit, TextScrollbarProc, kTextScrollbarSubclass, (DWORD_PTR)s);
        // Remove native bars once. Scrolling thereafter uses the editor's
        // documented text APIs, with no non-client paint interception.
        SetWindowLongPtrW(edit, GWL_STYLE, GetWindowLongPtrW(edit, GWL_STYLE) & ~(WS_VSCROLL | WS_HSCROLL));
        if (s->rich) {
            SendMessageW(edit, EM_SHOWSCROLLBAR, SB_VERT, FALSE);
            SendMessageW(edit, EM_SHOWSCROLLBAR, SB_HORZ, FALSE);
        }
        SetWindowPos(edit, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    if (contentHeight >= 0) s->contentHeight = contentHeight;
    if (viewportHeight >= 0) s->viewportHeight = viewportHeight;
    SyncTextScrollbar(s);
}
bool TextScrollbarNeedsScrolling(HWND edit) {
    auto* bar = (SidebarScrollbar*)GetPropW(edit, kSidebarScrollbarProp);
    return bar && bar->info.nMax - bar->info.nMin + 1 > (int)bar->info.nPage;
}

struct CanvasScrollbarTestState {
    OverlayScrollbar* vertical = nullptr;
    OverlayScrollbar* horizontal = nullptr;
    int trackMessages = 0;
};
static LRESULT CALLBACK CanvasScrollbarTestHost(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    auto* test = (CanvasScrollbarTestState*)data;
    if (msg == WM_VSCROLL || msg == WM_HSCROLL) {
        if (LOWORD(wp) == SB_THUMBTRACK) {
            auto* bar = msg == WM_VSCROLL ? test->vertical : test->horizontal;
            SCROLLINFO si{sizeof(si), SIF_POS};
            si.nPos = bar->nTrackPos;
            OverlayScrollbarSetInfo(bar, &si, true);
            test->trackMessages++;
        }
        return 0;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

bool TestCanvasScrollbars() {
    HWND owner = CreateWindowExW(0, WC_STATICW, L"Canvas scrollbar test", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, 0, 0,
                                 600, 400, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    CanvasScrollbarTestState test;
    test.vertical = OverlayScrollbarCreate(owner, OverlayScrollbar::Type::Vert, OverlayScrollbar::Mode::Standard);
    test.horizontal = OverlayScrollbarCreate(owner, OverlayScrollbar::Type::Horz, OverlayScrollbar::Mode::Standard);
    SetWindowSubclass(owner, CanvasScrollbarTestHost, 1, (DWORD_PTR)&test);
    bool ok = true;
    auto check = [&](bool pass, const char* name) {
        printf("Canvas scrollbars %s: %s\n", name, pass ? "PASS" : "FAIL");
        ok = pass && ok;
    };
    SCROLLINFO info{sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS};
    info.nMax = 200000;
    info.nPage = 50000;
    OverlayScrollbarSetInfo(test.vertical, &info, false);
    OverlayScrollbarSetInfo(test.horizontal, &info, false);
    OverlayScrollbarShow(test.vertical, true);
    OverlayScrollbarShow(test.horizontal, true);
    check(GetParent(test.vertical->hwnd) == owner && GetParent(test.horizontal->hwnd) == owner &&
              !(GetWindowLongPtrW(test.vertical->hwnd, GWL_EXSTYLE) & WS_EX_LAYERED) &&
              !(GetWindowLongPtrW(owner, GWL_STYLE) & (WS_VSCROLL | WS_HSCROLL)),
          "opaque children without native scrollbars");
    RECT host{}, v{}, h{};
    GetClientRect(owner, &host);
    GetWindowRect(test.vertical->hwnd, &v);
    GetWindowRect(test.horizontal->hwnd, &h);
    MapWindowPoints(HWND_DESKTOP, owner, (POINT*)&v, 2);
    MapWindowPoints(HWND_DESKTOP, owner, (POINT*)&h, 2);
    check(v.right == host.right && v.bottom == host.bottom && h.right == v.left && h.bottom == host.bottom,
          "both axes meet without overlap");
    Rect track = GetTrackRect(test.vertical);
    check(track.dy == h.top, "vertical thumb excludes bottom corner");
    OverlayScrollbar* testBars[] = {test.vertical, test.horizontal};
    for (auto* sb : testBars) {
        Rect barTrack = GetTrackRect(sb);
        Rect thumb = GetThumbRect(sb);
        Point emptyTrack(barTrack.x + (IsVert(sb) ? barTrack.dx / 2 : barTrack.dx - 1),
                         barTrack.y + (IsVert(sb) ? barTrack.dy - 1 : barTrack.dy / 2));
        auto paintedWidth = [&] {
            Rect painted = ScrollbarThumbPaintRect(sb);
            return IsVert(sb) ? painted.dx : painted.dy;
        };
        int idleWidth = paintedWidth();
        SendMessageW(sb->hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(emptyTrack.x, emptyTrack.y));
        check(!thumb.Contains(emptyTrack) && sb->mouseOverTrack && sb->hoverAnimating && sb->hoverMix < 1.f &&
                  paintedWidth() == idleWidth,
              IsVert(sb) ? "vertical track hover starts thumb fade" : "horizontal track hover starts thumb fade");
        sb->hoverTick -= kHoverFadeMs;
        SendMessageW(sb->hwnd, WM_TIMER, OverlayScrollbar::kTimerHoverFade, 0);
        check(sb->hoverMix == 1.f && !sb->hoverAnimating && paintedWidth() == idleWidth,
              "thumb fade reaches hover color without widening");
        SendMessageW(sb->hwnd, WM_MOUSELEAVE, 0, 0);
        sb->hoverTick -= kHoverFadeMs;
        SendMessageW(sb->hwnd, WM_TIMER, OverlayScrollbar::kTimerHoverFade, 0);
        check(!sb->mouseOverTrack && sb->hoverMix == 0.f && paintedWidth() == idleWidth,
              "leaving track fades back to idle color");
        int x = thumb.x + thumb.dx / 2;
        int y = thumb.y + thumb.dy / 2;
        SendMessageW(sb->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
        int delta = IsVert(sb) ? track.dy / 2 : host.right / 2;
        SendMessageW(sb->hwnd, WM_MOUSEMOVE, MK_LBUTTON,
                     MAKELPARAM(x + (IsVert(sb) ? 0 : delta), y + (IsVert(sb) ? delta : 0)));
        check(sb->isDragging && sb->nTrackPos > 65535 && sb->nPos == sb->nTrackPos && paintedWidth() == idleWidth,
              IsVert(sb) ? "vertical 32-bit thumb tracking" : "horizontal 32-bit thumb tracking");
        SendMessageW(sb->hwnd, WM_LBUTTONUP, 0, 0);
        check(!sb->isDragging && GetCapture() != sb->hwnd, "release thumb capture");
    }
    check(test.trackMessages == 2, "track messages reach document owner");
    info.fMask = SIF_POS;
    info.nPos = 999999;
    OverlayScrollbarSetInfo(test.vertical, &info, false);
    check(test.vertical->nPos == 150001, "position clamps to range and page");
    info.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    info.nMax = 99;
    info.nPage = 500;
    info.nPos = 80;
    OverlayScrollbarSetInfo(test.vertical, &info, false);
    check(test.vertical->nPage == 100 && test.vertical->nPos == 0, "page clamps when document fits");
    SidebarScrollbar sidebar;
    sidebar.host = owner;
    sidebar.hwnd = test.vertical->hwnd;
    sidebar.info = info;
    RECT sidebarIdle = SidebarThumbRect(&sidebar);
    sidebar.hot = true;
    sidebar.dragging = true;
    RECT sidebarActive = SidebarThumbRect(&sidebar);
    check(sidebarIdle.right - sidebarIdle.left == sidebarActive.right - sidebarActive.left,
          "sidebar hover and drag keep thumb width");
    OverlayScrollbarShow(test.horizontal, false);
    check(!(GetWindowLongPtrW(test.horizontal->hwnd, GWL_STYLE) & WS_VISIBLE) &&
              GetTrackRect(test.vertical).dy == host.bottom,
          "hiding horizontal bar restores vertical track");
    info.nMax = 200000;
    info.nPage = 50000;
    info.nPos = 70000;
    OverlayScrollbarSetInfo(test.vertical, &info, false);
    OverlayScrollbarSetMode(test.vertical, OverlayScrollbar::Mode::Smart);
    check((GetWindowLongPtrW(test.vertical->hwnd, GWL_EXSTYLE) & WS_EX_LAYERED) && test.vertical->nPos == 70000,
          "switch to smart mode preserves scroll state");
    int thinWidth = ScrollbarThumbPaintRect(test.vertical).dx;
    SetState(test.vertical, State::SmartThick);
    check(thinWidth > 0 && ScrollbarThumbPaintRect(test.vertical).dx == thinWidth,
          "smart track expansion keeps thumb width");
    OverlayScrollbarSetMode(test.vertical, OverlayScrollbar::Mode::Standard);
    check(GetParent(test.vertical->hwnd) == owner && test.vertical->nPos == 70000, "switch back restores opaque child");
    OverlayScrollbarShow(test.vertical, true);
    HDC dc = GetDC(owner);
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, test.vertical->thickWidth, host.bottom);
    HGDIOBJ old = SelectObject(mem, bmp);
    SendMessageW(test.vertical->hwnd, WM_PRINTCLIENT, (WPARAM)mem, PRF_CLIENT);
    check(GetPixel(mem, 0, host.bottom - 1) == ThemeTrackColor(), "track and corner use current theme color");
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(owner, dc);
    RECT beforeHide{}, afterHide{};
    GetWindowRect(test.vertical->hwnd, &beforeHide);
    OverlayScrollbarSetMode(test.vertical, OverlayScrollbar::Mode::AutoHide);
    check(GetParent(test.vertical->hwnd) == owner &&
              !(GetWindowLongPtrW(test.vertical->hwnd, GWL_EXSTYLE) & WS_EX_LAYERED),
          "auto-hide uses the same opaque child");
    SendMessageW(test.vertical->hwnd, WM_TIMER, OverlayScrollbar::kTimerAutoHide, 0);
    GetWindowRect(test.vertical->hwnd, &afterHide);
    check(!IsVisible(test.vertical) && IsActive(test.vertical) && EqualRect(&beforeHide, &afterHide) &&
              !(GetWindowLongPtrW(test.vertical->hwnd, GWL_STYLE) & WS_VISIBLE),
          "idle hides the whole scrollbar and retains viewport space");
    info.fMask = SIF_POS;
    info.nPos = 71000;
    OverlayScrollbarSetInfo(test.vertical, &info, true);
    check(IsVisible(test.vertical) && test.vertical->nPos == 71000, "scrolling reveals auto-hidden thumb");
    SendMessageW(test.vertical->hwnd, WM_TIMER, OverlayScrollbar::kTimerAutoHide, 0);
    Rect autoThumb = GetThumbRect(test.vertical);
    SendMessageW(test.vertical->hwnd, WM_MOUSEMOVE, 0,
                 MAKELPARAM(autoThumb.x + autoThumb.dx / 2, autoThumb.y + autoThumb.dy / 2));
    GetWindowRect(test.vertical->hwnd, &afterHide);
    check(IsVisible(test.vertical) && EqualRect(&beforeHide, &afterHide), "edge hover reveals without resizing");
    OverlayScrollbarShow(test.vertical, false);
    check(!IsActive(test.vertical) && !(GetWindowLongPtrW(test.vertical->hwnd, GWL_STYLE) & WS_VISIBLE),
          "no-scroll mode removes auto-hide target");
    OverlayScrollbarDestroy(test.vertical);
    OverlayScrollbarDestroy(test.horizontal);
    DestroyWindow(owner);
    fflush(stdout);
    return ok;
}
