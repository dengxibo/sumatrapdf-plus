/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/Dpi.h"
#include "utils/ScopedWin.h"
#include "utils/WinUtil.h"

#include "wingui/UIModels.h"
#include "wingui/Layout.h"
#include "wingui/WinGui.h"

#include "Settings.h"
#include "GlobalPrefs.h"
#include "AppSettings.h"
#include "DocController.h"
#include "EngineBase.h"
#include "DisplayModel.h"

#include "utils/Log.h"
#include "WindowTab.h"
#include "MainWindow.h"
#include "Commands.h"
#include "Toolbar.h"
#include "FloatingPopupStyle.h"
#include "Translations.h"
#include "ReadAloudBar.h"
#include "PdfPageAudio.h"
#include "TextToSpeech.h"
#include "MediaOverlayAudio.h"

// indices are part of the trace log read by the UI test scripts: append new buttons
enum RabBtn {
    kRabBtnPrev,
    kRabBtnBack,
    kRabBtnPlay,
    kRabBtnFwd,
    kRabBtnNext,
    kRabBtnRate,
    kRabBtnTime,
    kRabBtnFollow,
    kRabBtnClose,
    kRabBtnSettings,
    kRabBtnVolume,
    kRabBtnCount,
};

// left to right
static const int kRabLayoutOrder[] = {kRabBtnPrev,   kRabBtnBack,     kRabBtnPlay,   kRabBtnFwd,
                                      kRabBtnNext,   kRabBtnRate,     kRabBtnVolume, kRabBtnTime,
                                      kRabBtnFollow, kRabBtnSettings, kRabBtnClose};
static_assert(dimof(kRabLayoutOrder) == kRabBtnCount);

struct RabBar {
    MainWindow* win = nullptr;
    HWND hwnd = nullptr;
    ReadAloudBarSource* src = nullptr;
    HFONT font = nullptr;
    unsigned fontGeneration = 0;
    HFONT rateFont = nullptr;
    int dpi = 0;
    int layoutDpi = 0; // WM_DPICHANGED dpi; GetDpiForWindow can still be the old monitor
    Rect btn[kRabBtnCount];
    bool visibleBtn[kRabBtnCount]{};
    int hot = -1;
    int pressed = -1;
    bool tracking = false;
    char* labels[kRabBtnCount]{};
    Tooltip* tooltip = nullptr;
    int tipIds[kRabBtnCount]{};
    char* tips[kRabBtnCount]{};
    bool followEnabled = false;
    bool shownPlaying = false;
    // Top-left in the canvas after a drag. Kept only while this bar stays open.
    bool userPlaced = false;
    int placeX = 0;
    int placeY = 0;
    bool dragging = false;
    bool dragPending = false;
    bool volumeDragging = false;
    bool volumePressIcon = false;
    POINT dragDownScreen{};
    int dragOriginX = 0;
    int dragOriginY = 0;
};

static Vec<RabBar*> gRabBars;

static bool RabTraceOn() {
    static int on = -1;
    if (on < 0) {
        on = GetEnvironmentVariableW(L"SUMATRA_MO_TRACE", nullptr, 0) > 0 ? 1 : 0;
    }
    return on == 1;
}

static float gRabVolumeRestore = 1.f;

static constexpr int kRabIconDip = 16;
static constexpr int kRabButtonDip = 22;
static constexpr int kRabGapDip = 2;
// Toolbar glyphs are thin strokes, so full text color reads heavier here.
// This mix matches that brightness: less black on light themes, less white on dark.
static constexpr float kRabInkMix = 0.65f;
// Dense paper. Text underneath is only a faint shadow; icons and labels stay solid.
static constexpr BYTE kRabPlateAlpha = 236;
static constexpr BYTE kRabHoverAlpha = 250;
static constexpr BYTE kRabEdgeAlpha = 140;

static const char* kRabSvgPrev =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"><path d="M5 5V19 M19 5L8 12L19 19Z"/></svg>)";
static const char* kRabSvgNext =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"><path d="M19 5V19 M5 5L16 12L5 19Z"/></svg>)";
static const char* kRabSvgPlay =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"><path d="M7 4L20 12L7 20Z"/></svg>)";
static const char* kRabSvgPause =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"><path d="M8 5V19 M16 5V19"/></svg>)";
static const char* kRabSvgSettings =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"><g transform="translate(12 12) scale(0.9) translate(-12 -12) " stroke-width="1.6667"><path stroke-width="1.22" d="M9.5 3H14.5L15 6L17 7L20 6L22 10 L19.5 12L19.5 14L21 16L18.5 20L15.5 19 L14 21H10L8.5 19L5.5 20L3 16 L4.5 14V12L2 10L4 6L7 7L9 6Z"/><circle cx="12" cy="12" r="3.3"/></g></svg>)";
static const char* kRabSvgClose =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"><path d="M5 5L19 19 M19 5L5 19"/></svg>)";

// 24×24 artwork. The speaker path is identical in every volume icon, so the body does not shift.
static const char* kRabSvgEye =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round">)"
    R"(<g transform="translate(12 12) scale(0.95) translate(-12 -12) " stroke-width="1.5789">)"
    R"(<path d="M2 12Q12 0 22 12Q12 24 2 12Z"/>)"
    R"(<circle cx="12" cy="12" r="3.1" fill="currentColor" stroke="none"/>)"
    R"(</g></svg>)";
// Speaker artwork is scaled 5% about the center. Stroke width is reduced by the same factor so the ink stays 1.5.
static const char* kRabSvgVolumeMute =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"><g transform="translate(12 12) scale(1.05) translate(-12 -12) " stroke-width="1.4286">)"
    R"(<path d="M3 9H6.5L11 5V19L6.5 15H3Z"/>)"
    R"(<path d="M15 9.5L20 14.5M20 9.5L15 14.5"/>)"
    R"(</g></svg>)";
static const char* kRabSvgVolumeMin =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"><g transform="translate(12 12) scale(1.05) translate(-12 -12) " stroke-width="1.4286">)"
    R"(<path d="M3 9H6.5L11 5V19L6.5 15H3Z"/>)"
    R"(</g></svg>)";
static const char* kRabSvgVolumeLow =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"><g transform="translate(12 12) scale(1.05) translate(-12 -12) " stroke-width="1.4286">)"
    R"(<path d="M3 9H6.5L11 5V19L6.5 15H3Z"/>)"
    R"(<path d="M13.83 9.17A4 4 0 0 1 13.83 14.83"/>)"
    R"(</g></svg>)";
static const char* kRabSvgVolumeMid =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"><g transform="translate(12 12) scale(1.05) translate(-12 -12) " stroke-width="1.4286">)"
    R"(<path d="M3 9H6.5L11 5V19L6.5 15H3Z"/>)"
    R"(<path d="M13.83 9.17A4 4 0 0 1 13.83 14.83"/>)"
    R"(<path d="M16.16 6.84A7.3 7.3 0 0 1 16.16 17.16"/>)"
    R"(</g></svg>)";
static const char* kRabSvgVolumeHigh =
    R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"><g transform="translate(12 12) scale(1.05) translate(-12 -12) " stroke-width="1.4286">)"
    R"(<path d="M3 9H6.5L11 5V19L6.5 15H3Z"/>)"
    R"(<path d="M13.83 9.17A4 4 0 0 1 13.83 14.83"/>)"
    R"(<path d="M16.16 6.84A7.3 7.3 0 0 1 16.16 17.16"/>)"
    R"(<path d="M18.50 4.50A10.6 10.6 0 0 1 18.50 19.50"/>)"
    R"(</g></svg>)";

static bool RabIsSvgBtn(int i) {
    return i == kRabBtnPrev || i == kRabBtnPlay || i == kRabBtnNext || i == kRabBtnFollow || i == kRabBtnSettings ||
           i == kRabBtnClose;
}

static const char* RabVolumeSvg(float v) {
    int pct = (int)(v * 100.f + 0.5f);
    if (pct <= 0) {
        return kRabSvgVolumeMute;
    }
    if (pct <= 10) {
        return kRabSvgVolumeMin;
    }
    if (pct <= 33) {
        return kRabSvgVolumeLow;
    }
    if (pct <= 66) {
        return kRabSvgVolumeMid;
    }
    return kRabSvgVolumeHigh;
}

static float RabVolume();

static const char* RabButtonSvg(RabBar* bar, int i) {
    switch (i) {
        case kRabBtnPrev:
            return kRabSvgPrev;
        case kRabBtnNext:
            return kRabSvgNext;
        case kRabBtnPlay:
            return bar->src && bar->src->IsPlaying(bar->win) ? kRabSvgPause : kRabSvgPlay;
        case kRabBtnFollow:
            return kRabSvgEye;
        case kRabBtnSettings:
            return kRabSvgSettings;
        case kRabBtnClose:
            return kRabSvgClose;
        case kRabBtnVolume:
            return RabVolumeSvg(RabVolume());
        default:
            return nullptr;
    }
}

// the source does not offer this button at all (no slot is reserved for it)
static bool RabBtnUnsupported(RabBar* bar, int i) {
    if (i == kRabBtnBack || i == kRabBtnFwd) {
        return !bar->src->CanSeek(bar->win);
    }
    if (i == kRabBtnTime) {
        return !bar->src->HasTime(bar->win);
    }
    return false;
}

static TempStr RabRateLabelTemp(double rate) {
    return str::FormatTemp("%gx", rate);
}

static const double kRabRates[] = {0.25, 0.5, 0.75, 1.0, 1.25, 1.5, 1.75, 2.0};

// themed speed list; the system menu stays white (or the OS dark color) and
// does not follow Warm / White / Dracula / Black
struct RabRatePopup {
    RabBar* bar = nullptr;
    HFONT font = nullptr;
    int hot = -1;
    int checked = -1;
    int chosen = -1;
    bool done = false;
    Rect itemRc[dimof(kRabRates)];
};

static LRESULT CALLBACK RabRateWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* pop = (RabRatePopup*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        auto* cs = (CREATESTRUCTW*)lp;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    if (!pop) {
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdcWin = BeginPaint(hwnd, &ps);
            Rect rc = ClientRect(hwnd);
            DoubleBuffer buffer(hwnd, rc);
            HDC hdc = buffer.GetDC();
            COLORREF bg = FloatingToolPanelBg();
            RECT fillRc = ToRECT(rc);
            FillRect(hdc, &fillRc, AutoDeleteBrush(CreateSolidBrush(bg)));
            int radius = DpiScale(hwnd, 8);
            FillFloatingPopupRoundedRect(hdc, rc, radius, bg);
            Rect inner = rc;
            inner.dx -= 1;
            inner.dy -= 1;
            StrokeFloatingPopupRoundedRect(hdc, inner, radius, FloatingToolPanelBorder());
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, FloatingPopupTextColor());
            HGDIOBJ prev = SelectObject(hdc, pop->font);
            int hoverRadius = DpiScale(hwnd, 4);
            COLORREF hover = FloatingToolButtonHoverBg();
            for (int i = 0; i < (int)dimof(kRabRates); i++) {
                Rect ir = pop->itemRc[i];
                if (i == pop->hot) {
                    Rect hr = ir;
                    int insetX = DpiScale(hwnd, 4);
                    int insetY = DpiScale(hwnd, 1);
                    hr.x += insetX;
                    hr.dx -= insetX * 2;
                    hr.y += insetY;
                    hr.dy -= insetY * 2;
                    FillFloatingPopupRoundedRect(hdc, hr, hoverRadius, hover);
                }
                int checkDx = DpiScale(hwnd, 22);
                if (i == pop->checked) {
                    RECT ck{ir.x, ir.y, ir.x + checkDx, ir.y + ir.dy};
                    DrawTextW(hdc, L"\u2713", 1, &ck, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
                }
                RECT tr{ir.x + checkDx, ir.y, ir.x + ir.dx - DpiScale(hwnd, 8), ir.y + ir.dy};
                WCHAR* label = ToWStrTemp(RabRateLabelTemp(kRabRates[i]));
                DrawTextW(hdc, label, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
            }
            SelectObject(hdc, prev);
            buffer.Flush(hdcWin);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEMOVE: {
            int x = GET_X_LPARAM(lp);
            int y = GET_Y_LPARAM(lp);
            int hot = -1;
            for (int i = 0; i < (int)dimof(kRabRates); i++) {
                if (pop->itemRc[i].Contains(Point(x, y))) {
                    hot = i;
                    break;
                }
            }
            if (hot != pop->hot) {
                pop->hot = hot;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            int x = GET_X_LPARAM(lp);
            int y = GET_Y_LPARAM(lp);
            for (int i = 0; i < (int)dimof(kRabRates); i++) {
                if (pop->itemRc[i].Contains(Point(x, y))) {
                    pop->chosen = i;
                    break;
                }
            }
            pop->done = true;
            return 0;
        }
        case WM_RBUTTONUP:
            pop->done = true;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void RabChooseRate(RabBar* bar) {
    if (!bar->src || !bar->win) {
        return;
    }
    static bool registered = false;
    static constexpr const WCHAR* kClass = L"SUMATRA_PDF_READ_ALOUD_RATE";
    if (!registered) {
        WNDCLASSEXW wcex{};
        wcex.cbSize = sizeof(wcex);
        wcex.style = CS_DROPSHADOW;
        wcex.lpfnWndProc = RabRateWndProc;
        wcex.hInstance = GetModuleHandleW(nullptr);
        wcex.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wcex.lpszClassName = kClass;
        RegisterClassExW(&wcex);
        registered = true;
    }

    HDC hdc = GetDC(bar->hwnd);
    HFONT prev = (HFONT)SelectObject(hdc, bar->font);
    int textDx = 0;
    int textDy = 0;
    for (double rate : kRabRates) {
        WCHAR* label = ToWStrTemp(RabRateLabelTemp(rate));
        SIZE sz{};
        GetTextExtentPoint32W(hdc, label, str::Leni(label), &sz);
        textDx = std::max(textDx, (int)sz.cx);
        textDy = std::max(textDy, (int)sz.cy);
    }
    SelectObject(hdc, prev);
    ReleaseDC(bar->hwnd, hdc);

    int padY = DpiScale(bar->hwnd, 4);
    int itemDy = textDy + DpiScale(bar->hwnd, 8);
    int checkDx = DpiScale(bar->hwnd, 22);
    int dx = checkDx + textDx + DpiScale(bar->hwnd, 16);
    int dy = padY * 2 + itemDy * (int)dimof(kRabRates);

    RabRatePopup pop;
    pop.bar = bar;
    pop.font = bar->font;
    pop.hot = -1;
    double cur = bar->src->Rate(bar->win);
    for (int i = 0; i < (int)dimof(kRabRates); i++) {
        pop.itemRc[i] = Rect(0, padY + i * itemDy, dx, itemDy);
        double d = cur - kRabRates[i];
        if (d < 0) {
            d = -d;
        }
        if (d < 0.01) {
            pop.checked = i;
            pop.hot = i;
        }
    }

    Rect btn = bar->btn[kRabBtnRate];
    POINT pt{btn.x, btn.y};
    ClientToScreen(bar->hwnd, &pt);
    int x = pt.x;
    int y = pt.y - DpiScale(bar->hwnd, 4) - dy;
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    if (GetMonitorInfoW(mon, &mi)) {
        RECT wa = mi.rcWork;
        if (x + dx > wa.right) {
            x = wa.right - dx;
        }
        if (x < wa.left) {
            x = wa.left;
        }
        if (y < wa.top) {
            y = pt.y + btn.dy + DpiScale(bar->hwnd, 4);
        }
        if (y + dy > wa.bottom) {
            y = wa.bottom - dy;
        }
    }

    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kClass, L"", WS_POPUP, x, y, dx, dy,
                                bar->win->hwndFrame, nullptr, GetModuleHandleW(nullptr), &pop);
    if (!hwnd) {
        return;
    }
    UpdateFloatingPopupWindowRgn(hwnd, 8);
    ShowWindow(hwnd, SW_SHOWNA);
    UpdateWindow(hwnd);
    SetCapture(hwnd);

    MSG msg;
    while (!pop.done) {
        BOOL got = GetMessageW(&msg, nullptr, 0, 0);
        if (got == 0) {
            pop.done = true;
            PostQuitMessage((int)msg.wParam);
            break;
        }
        if (got < 0) {
            break;
        }
        if (msg.message == WM_KEYDOWN) {
            if (msg.wParam == VK_ESCAPE) {
                pop.done = true;
                continue;
            }
            if (msg.wParam == VK_RETURN) {
                pop.chosen = pop.hot >= 0 ? pop.hot : pop.checked;
                pop.done = true;
                continue;
            }
            if (msg.wParam == VK_UP || msg.wParam == VK_DOWN) {
                int n = (int)dimof(kRabRates);
                int hot = pop.hot >= 0 ? pop.hot : 0;
                hot += msg.wParam == VK_DOWN ? 1 : -1;
                if (hot < 0) {
                    hot = n - 1;
                }
                if (hot >= n) {
                    hot = 0;
                }
                pop.hot = hot;
                InvalidateRect(hwnd, nullptr, FALSE);
                continue;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (GetCapture() == hwnd) {
        ReleaseCapture();
    }
    DestroyWindow(hwnd);
    if (pop.chosen >= 0 && pop.chosen < (int)dimof(kRabRates)) {
        bar->src->SetRate(bar->win, kRabRates[pop.chosen]);
    }
}

static const char* RabLabel(RabBar* bar, int i) {
    MainWindow* win = bar->win;
    ReadAloudBarSource* src = bar->src;
    switch (i) {
        case kRabBtnPrev:
        case kRabBtnNext:
        case kRabBtnFollow:
        case kRabBtnSettings:
        case kRabBtnClose:
        case kRabBtnVolume:
            return "";
        case kRabBtnBack:
            return "-10s";
        case kRabBtnPlay:
            // Kept so a play/pause change still refreshes the bar. The glyph is the SVG.
            return src->IsPlaying(win) ? "pause" : "play";
        case kRabBtnFwd:
            return "+10s";
        case kRabBtnRate:
            return RabRateLabelTemp(src->Rate(win));
        case kRabBtnTime:
            return src->HasTime(win) ? src->TimeLabelTemp(win) : (TempStr) "";
    }
    return "";
}

static float RabVolume() {
    float v = gGlobalPrefs ? gGlobalPrefs->readAloudVolume : 1.f;
    if (v < 0.f) {
        v = 0.f;
    }
    if (v > 1.f) {
        v = 1.f;
    }
    return v;
}

static Rect RabVolumeIconRect(RabBar* bar) {
    Rect r = bar->btn[kRabBtnVolume];
    return Rect(r.x, r.y, r.dy, r.dy);
}

static Rect RabVolumeTrackRect(RabBar* bar) {
    Rect r = bar->btn[kRabBtnVolume];
    int gap = DpiScale(bar->hwnd, 4);
    int pad = DpiScale(bar->hwnd, 2);
    int x = r.x + r.dy + gap;
    int dx = r.dx - (x - r.x) - pad;
    if (dx < 1) {
        dx = 1;
    }
    return Rect(x, r.y, dx, r.dy);
}

static const char* RabTooltip(RabBar* bar, int i) {
    ReadAloudBarSource* src = bar->src;
    switch (i) {
        case kRabBtnPrev:
            return src->PrevTooltip();
        case kRabBtnBack:
            return _TRA("Back 10 seconds");
        case kRabBtnPlay:
            return src->PlayTooltip();
        case kRabBtnFwd:
            return _TRA("Forward 10 seconds");
        case kRabBtnNext:
            return src->NextTooltip();
        case kRabBtnRate:
            return _TRA("Playback speed");
        case kRabBtnVolume: {
            int pct = (int)(RabVolume() * 100.f + 0.5f);
            return str::FormatTemp("%s %d%%", _TRA("Volume"), pct);
        }
        case kRabBtnFollow:
            return _TRA("Go to current reading position");
        case kRabBtnSettings:
            return _TRA("Read Aloud Settings");
        case kRabBtnClose:
            return src->CloseTooltip();
    }
    return nullptr;
}

static void RabEnsureFonts(RabBar* bar) {
    int dpi = bar->layoutDpi;
    bar->layoutDpi = 0;
    // Child GetDpiForWindow can still describe the previous monitor while the
    // frame is processing WM_DPICHANGED. Use the same DPI as the main chrome.
    if (bar->win && bar->win->frameDpi > 0) {
        dpi = bar->win->frameDpi;
    }
    if (dpi < 72) {
        dpi = DpiGet(bar->hwnd);
    }
    unsigned generation = GetUiFontGeneration();
    if (bar->font && bar->dpi == dpi && bar->fontGeneration == generation) {
        return;
    }
    if (bar->rateFont) {
        DeleteObject(bar->rateFont);
        bar->rateFont = nullptr;
    }
    bar->dpi = dpi;
    bar->fontGeneration = generation;
    bar->font = GetAppFontForDpi(dpi);
    LOGFONTW rateLf{};
    if (GetObjectW(bar->font, sizeof(rateLf), &rateLf)) {
        rateLf.lfHeight = -MulDiv(11, dpi, 96);
        rateLf.lfWeight = FW_NORMAL;
        bar->rateFont = CreateFontIndirectW(&rateLf);
    }
}

bool TestReadAloudBarDpiFonts() {
    RabBar bar;
    bool ok = true;
    int dpis[] = {96, 144, 192, 96, 192, 144, 96};
    for (int dpi : dpis) {
        bar.layoutDpi = dpi;
        RabEnsureFonts(&bar);
        LOGFONTW expected{};
        GetObjectW(bar.font, sizeof(expected), &expected);
        InvalidateUiFonts();
        GetAppFontForDpi(dpi == 96 ? 192 : 96);
        bar.layoutDpi = dpi;
        RabEnsureFonts(&bar);
        LOGFONTW actual{};
        bool valid = GetObjectW(bar.font, sizeof(actual), &actual) && actual.lfHeight == expected.lfHeight &&
                     bar.fontGeneration == GetUiFontGeneration();
        printf("Read aloud bar DPI %d after font cache reset: %s\n", dpi, valid ? "PASS" : "FAIL");
        ok = ok && valid;
    }
    if (bar.rateFont) {
        DeleteObject(bar.rateFont);
    }
    return ok;
}

static int RabPx(const RabBar* bar, int dip) {
    int dpi = bar->dpi > 0 ? bar->dpi : 96;
    return MulDiv(dip, dpi, 96);
}

static float RabPxF(const RabBar* bar, float dip) {
    float dpi = bar->dpi > 0 ? (float)bar->dpi : 96.f;
    return dip * dpi / 96.f;
}

static int RabTextDx(RabBar* bar, HDC hdc, int i, const char* s) {
    HFONT f = (i == kRabBtnRate && bar->rateFont) ? bar->rateFont : bar->font;
    HGDIOBJ prev = SelectObject(hdc, f);
    WCHAR* ws = ToWStrTemp(s);
    SIZE sz{};
    GetTextExtentPoint32W(hdc, ws, str::Leni(ws), &sz);
    SelectObject(hdc, prev);
    return sz.cx;
}

// returns bar size
static Size RabLayout(RabBar* bar, int maxDx) {
    RabEnsureFonts(bar);
    HDC hdc = GetDC(bar->hwnd);
    int pad = RabPx(bar, 3);
    int btnDy = RabPx(bar, kRabButtonDip);
    int gap = RabPx(bar, kRabGapDip);
    int dxs[kRabBtnCount];
    bool fits[kRabBtnCount];
    int total = 2 * pad - gap;
    for (int i = 0; i < kRabBtnCount; i++) {
        fits[i] = !RabBtnUnsupported(bar, i);
        dxs[i] = 0;
        if (!fits[i]) {
            continue;
        }
        int dx = btnDy;
        if (!RabIsSvgBtn(i)) {
            const char* s = RabLabel(bar, i);
            dx = RabTextDx(bar, hdc, i, s) + RabPx(bar, 8);
            if (i == kRabBtnTime) {
                dx = RabTextDx(bar, hdc, i, "00:00:00 / 00:00:00") + RabPx(bar, 6);
            } else if (i == kRabBtnRate) {
                dx = RabTextDx(bar, hdc, i, "1.75x") + RabPx(bar, 8);
            } else if (i == kRabBtnVolume) {
                dx = btnDy + RabPx(bar, 48);
            }
            dx = std::max(dx, btnDy);
        }
        dxs[i] = dx;
        total += dxs[i] + gap;
    }
    ReleaseDC(bar->hwnd, hdc);
    // narrow canvas: drop the least essential controls first
    static const int kDropOrder[] = {kRabBtnTime, kRabBtnRate, kRabBtnBack, kRabBtnFwd, kRabBtnSettings, kRabBtnVolume};
    for (int k = 0; k < (int)dimof(kDropOrder) && total > maxDx; k++) {
        int i = kDropOrder[k];
        if (fits[i]) {
            fits[i] = false;
            total -= dxs[i] + gap;
        }
    }
    int x = pad;
    for (int i : kRabLayoutOrder) {
        if (!fits[i]) {
            bar->btn[i] = Rect();
            bar->visibleBtn[i] = false;
            continue;
        }
        bar->visibleBtn[i] = true;
        bar->btn[i] = Rect(x, pad, dxs[i], btnDy);
        x += dxs[i] + gap;
    }
    return Size(x - gap + pad, btnDy + 2 * pad);
}

// Defined in Toolbar.cpp. GDI+ composite, so icon edges stay smooth on a translucent plate.
void DrawSvgIconData(Gdiplus::Graphics& g, const Rect& dest, const char* svg, COLORREF color, BYTE alpha);

static Gdiplus::Color RabArgb(COLORREF col, BYTE alpha) {
    return Gdiplus::Color(alpha, GetRValue(col), GetGValue(col), GetBValue(col));
}

static void RabAddRound(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float radius) {
    float d = radius * 2.f;
    if (d > w) {
        d = w;
    }
    if (d > h) {
        d = h;
    }
    if (d < 1.f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    path.AddArc(x, y, d, d, 180.f, 90.f);
    path.AddArc(x + w - d, y, d, d, 270.f, 90.f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.f, 90.f);
    path.AddArc(x, y + h - d, d, d, 90.f, 90.f);
    path.CloseFigure();
}

static void RabFillRound(Gdiplus::Graphics& g, const Rect& rc, float radius, Gdiplus::Color col) {
    if (rc.dx < 2 || rc.dy < 2) {
        return;
    }
    Gdiplus::GraphicsPath path;
    RabAddRound(path, (float)rc.x, (float)rc.y, (float)rc.dx, (float)rc.dy, radius);
    Gdiplus::SolidBrush br(col);
    g.FillPath(&br, &path);
}

static void RabStrokeRound(Gdiplus::Graphics& g, const Rect& rc, float radius, Gdiplus::Color col) {
    if (rc.dx < 2 || rc.dy < 2) {
        return;
    }
    float x = (float)rc.x + 0.5f;
    float y = (float)rc.y + 0.5f;
    float w = (float)rc.dx - 1.f;
    float h = (float)rc.dy - 1.f;
    if (w < 1.f || h < 1.f) {
        return;
    }
    Gdiplus::GraphicsPath path;
    RabAddRound(path, x, y, w, h, radius);
    Gdiplus::Pen pen(col, 1.f);
    g.DrawPath(&pen, &path);
}

static void RabFillCapsule(Gdiplus::Graphics& g, float x, float y, float w, float h, COLORREF col) {
    if (w < 1.f || h < 1.f) {
        return;
    }
    Gdiplus::SolidBrush br(Gdiplus::Color(GetRValue(col), GetGValue(col), GetBValue(col)));
    if (w <= h) {
        g.FillEllipse(&br, x, y, w, h);
        return;
    }
    Gdiplus::GraphicsPath path;
    path.AddArc(x, y, h, h, 90.f, 180.f);
    path.AddArc(x + w - h, y, h, h, 270.f, 180.f);
    path.CloseFigure();
    g.FillPath(&br, &path);
}

static Rect RabSvgDest(RabBar* bar, Rect host) {
    int px = RabPx(bar, kRabIconDip);
    px = std::min(px, std::min(host.dx, host.dy));
    return Rect(host.x + (host.dx - px) / 2, host.y + (host.dy - px) / 2, px, px);
}

static COLORREF RabIconInk(COLORREF bg, COLORREF fg) {
    return BlendFloatingPopupColors(bg, fg, kRabInkMix);
}

static void RabPaintVolume(RabBar* bar, Gdiplus::Graphics& g, COLORREF fg, COLORREF bg) {
    Rect slot = bar->btn[kRabBtnVolume];
    bool hot = bar->hot == kRabBtnVolume || bar->pressed == kRabBtnVolume;
    float v = RabVolume();

    Rect track = RabVolumeTrackRect(bar);
    float trackH = RabPxF(bar, 2.f);
    float thumb = RabPxF(bar, 8.f);
    float borderW = RabPxF(bar, 1.2f);
    float cy = (float)slot.y + (float)slot.dy / 2.f;
    float grooveX = (float)track.x;
    float grooveW = (float)track.dx;
    float grooveY = cy - trackH / 2.f;
    int fillDx = (int)(grooveW * v + 0.5f);
    if (fillDx < 0) {
        fillDx = 0;
    }
    if (fillDx > track.dx) {
        fillDx = track.dx;
    }
    float cx = grooveX + (float)fillDx;
    float minX = grooveX + thumb / 2.f;
    float maxX = grooveX + grooveW - thumb / 2.f;
    if (cx < minX) {
        cx = minX;
    }
    if (cx > maxX) {
        cx = maxX;
    }

    COLORREF trackColor = BlendFloatingPopupColors(bg, fg, 0.23f);
    COLORREF activeColor = BlendFloatingPopupColors(bg, fg, 0.55f);
    float ringMix = 0.75f;
    if (bar->volumeDragging) {
        ringMix = 1.f;
    } else if (hot) {
        ringMix = 0.90f;
    }
    COLORREF thumbFill = bg;
    COLORREF ring = BlendFloatingPopupColors(bg, fg, ringMix);
    RabFillCapsule(g, grooveX, grooveY, grooveW, trackH, trackColor);
    float activeW = cx - grooveX;
    if (activeW > trackH) {
        RabFillCapsule(g, grooveX, grooveY, activeW, trackH, activeColor);
    }
    // Solid paper under the ring, so the track does not cross the hole.
    Gdiplus::SolidBrush knob(RabArgb(thumbFill, 255));
    g.FillEllipse(&knob, cx - thumb / 2.f, cy - thumb / 2.f, thumb, thumb);
    float ringD = thumb - borderW;
    Gdiplus::Pen border(Gdiplus::Color(GetRValue(ring), GetGValue(ring), GetBValue(ring)), borderW);
    g.DrawEllipse(&border, cx - ringD / 2.f, cy - ringD / 2.f, ringD, ringD);
}

static void RabPresent(RabBar* bar) {
    if (!bar->hwnd || !bar->src) {
        return;
    }
    RabEnsureFonts(bar);
    Rect rc = ClientRect(bar->hwnd);
    int w = rc.dx;
    int h = rc.dy;
    if (w < 2 || h < 2) {
        return;
    }
    Gdiplus::Bitmap bmp(w, h, PixelFormat32bppPARGB);
    if (bmp.GetLastStatus() != Gdiplus::Ok) {
        return;
    }

    COLORREF bg = FloatingPopupBg();
    COLORREF fg = FloatingPopupTextColor();
    COLORREF ink = RabIconInk(bg, fg);
    COLORREF muted = FloatingPopupMutedTextColor();
    int radius = DpiScale(bar->hwnd, 6);
    int hoverRadius = DpiScale(bar->hwnd, 4);
    {
        Gdiplus::Graphics g(&bmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        g.SetCompositingMode(Gdiplus::CompositingModeSourceOver);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));
        RabFillRound(g, rc, (float)radius, RabArgb(bg, kRabPlateAlpha));
        RabStrokeRound(g, rc, (float)radius, RabArgb(FloatingPopupBorderColor(), kRabEdgeAlpha));

        for (int i = 0; i < kRabBtnCount; i++) {
            if (!bar->visibleBtn[i]) {
                continue;
            }
            bool followOn = i != kRabBtnFollow || bar->followEnabled;
            bool clickable = i != kRabBtnTime && followOn;
            bool hot = clickable && (bar->hot == i || bar->pressed == i);
            if (i == kRabBtnVolume) {
                hot = hot && !bar->volumeDragging;
            }
            if (hot) {
                COLORREF hb = i == kRabBtnClose ? FloatingPopupCloseHoverBg(bg) : FloatingPopupHoverBg(bg);
                Rect hr = i == kRabBtnVolume ? RabVolumeIconRect(bar) : bar->btn[i];
                RabFillRound(g, hr, (float)hoverRadius, RabArgb(hb, kRabHoverAlpha));
            }
        }
        if (bar->visibleBtn[kRabBtnVolume]) {
            RabPaintVolume(bar, g, fg, bg);
        }

        HDC ref = GetDC(nullptr);
        Gdiplus::Font labelFont(ref, bar->font);
        Gdiplus::Font rateGdi(ref, bar->rateFont ? bar->rateFont : bar->font);
        ReleaseDC(nullptr, ref);
        Gdiplus::StringFormat fmt;
        fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
        fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        for (int i = 0; i < kRabBtnCount; i++) {
            if (!bar->visibleBtn[i] || RabButtonSvg(bar, i)) {
                continue;
            }
            COLORREF col = i == kRabBtnTime ? muted : ink;
            Gdiplus::SolidBrush br(RabArgb(col, 255));
            Rect r = bar->btn[i];
            Gdiplus::RectF box((float)r.x, (float)r.y, (float)r.dx, (float)r.dy);
            WCHAR* text = ToWStrTemp(RabLabel(bar, i));
            Gdiplus::Font* face = (i == kRabBtnRate && bar->rateFont) ? &rateGdi : &labelFont;
            if (face->GetLastStatus() == Gdiplus::Ok) {
                g.DrawString(text, -1, face, box, &fmt, &br);
            }
        }

        for (int i = 0; i < kRabBtnCount; i++) {
            const char* svg = bar->visibleBtn[i] ? RabButtonSvg(bar, i) : nullptr;
            if (!svg) {
                continue;
            }
            bool followOn = i != kRabBtnFollow || bar->followEnabled;
            // Disabled follow is the same ink at about 30% opacity. No per-icon colors.
            BYTE opacity = (i == kRabBtnFollow && !followOn) ? 77 : 255;
            Rect host = i == kRabBtnVolume ? RabVolumeIconRect(bar) : bar->btn[i];
            DrawSvgIconData(g, RabSvgDest(bar, host), svg, ink, opacity);
        }
    }

    Gdiplus::Rect lockRc(0, 0, w, h);
    Gdiplus::BitmapData data{};
    if (bmp.LockBits(&lockRc, Gdiplus::ImageLockModeRead, PixelFormat32bppPARGB, &data) != Gdiplus::Ok) {
        return;
    }
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (dib && bits) {
        int dstStride = w * 4;
        for (int row = 0; row < h; row++) {
            memcpy((BYTE*)bits + (size_t)row * dstStride, (BYTE*)data.Scan0 + (size_t)row * data.Stride, dstStride);
        }
        HGDIOBJ old = SelectObject(mem, dib);
        POINT src{0, 0};
        SIZE sz{w, h};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(bar->hwnd, nullptr, nullptr, &sz, mem, &src, 0, &blend, ULW_ALPHA);
        SelectObject(mem, old);
    }
    bmp.UnlockBits(&data);
    if (dib) {
        DeleteObject(dib);
    }
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
}

static void RabRedraw(RabBar* bar) {
    if (bar) {
        RabPresent(bar);
    }
}

static int RabHitTest(RabBar* bar, int x, int y) {
    for (int i = 0; i < kRabBtnCount; i++) {
        if (bar->visibleBtn[i] && i != kRabBtnTime && bar->btn[i].Contains(Point(x, y))) {
            return i;
        }
    }
    return -1;
}

static void RabClick(RabBar* bar, int i) {
    MainWindow* win = bar->win;
    ReadAloudBarSource* src = bar->src;
    if (!src) {
        return;
    }
    if (RabTraceOn()) {
        logf("rab: click btn=%d src=%s\n", i, src->Name());
    }
    switch (i) {
        case kRabBtnPrev:
            src->Prev(win);
            break;
        case kRabBtnNext:
            src->Next(win);
            break;
        case kRabBtnBack:
            src->Skip(win, -1);
            break;
        case kRabBtnFwd:
            src->Skip(win, 1);
            break;
        case kRabBtnPlay:
            src->TogglePlay(win);
            break;
        case kRabBtnRate:
            RabChooseRate(bar);
            break;
        case kRabBtnFollow:
            if (!src->CanFollow(win)) {
                return;
            }
            src->Follow(win);
            break;
        case kRabBtnSettings:
            HwndSendCommand(win->hwndFrame, CmdReadAloudSettings);
            return;
        case kRabBtnClose:
            src->Close(win);
            break;
    }
    // the click may have closed the window's bar
    for (RabBar* b : gRabBars) {
        if (b->win == win) {
            ReadAloudBarUpdate(win);
            break;
        }
    }
}

static RabBar* RabFromHwnd(HWND hwnd) {
    for (RabBar* b : gRabBars) {
        if (b->hwnd == hwnd) {
            return b;
        }
    }
    return nullptr;
}

static void RabSetHot(RabBar* bar, int hot) {
    if (bar->hot == hot) {
        return;
    }
    bar->hot = hot;
    RabRedraw(bar);
}

static void RabUpdateTooltips(RabBar* bar) {
    if (!bar->tooltip) {
        bar->tooltip = new Tooltip();
        Tooltip::CreateArgs args;
        args.parent = bar->hwnd;
        args.font = bar->font;
        bar->tooltip->Create(args);
    }
    for (int i = 0; i < kRabBtnCount; i++) {
        const char* tip = RabTooltip(bar, i);
        if (!tip) {
            continue;
        }
        Rect r = bar->visibleBtn[i] ? bar->btn[i] : Rect();
        if (bar->tipIds[i] <= 0) {
            bar->tipIds[i] = bar->tooltip->Add(tip, r, false);
        } else {
            bar->tooltip->Update(bar->tipIds[i], tip, r, false);
        }
        str::ReplaceWithCopy(&bar->tips[i], tip);
    }
}

static bool RabTooltipsChanged(RabBar* bar) {
    for (int i = 0; i < kRabBtnCount; i++) {
        const char* tip = RabTooltip(bar, i);
        if (tip && !str::Eq(tip, bar->tips[i])) {
            return true;
        }
    }
    return false;
}

// A normal window can be as tall as the monitor and cover the taskbar. The
// canvas then extends under the taskbar, and a bar placed on the canvas
// bottom is hidden. Fullscreen keeps the taskbar behind the page.
static Rect RabVisibleCanvasRect(MainWindow* win) {
    Rect crc = ClientRect(win->hwndCanvas);
    if (!win || win->isFullScreen || win->presentation) {
        return crc;
    }
    RECT canvas{};
    if (!GetWindowRect(win->hwndCanvas, &canvas)) {
        return crc;
    }
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    HMONITOR mon = MonitorFromWindow(win->hwndCanvas, MONITOR_DEFAULTTONEAREST);
    if (!mon || !GetMonitorInfoW(mon, &mi)) {
        return crc;
    }
    RECT vis{};
    if (!IntersectRect(&vis, &canvas, &mi.rcWork)) {
        return crc;
    }
    POINT tl{vis.left, vis.top};
    POINT br{vis.right, vis.bottom};
    ScreenToClient(win->hwndCanvas, &tl);
    ScreenToClient(win->hwndCanvas, &br);
    Rect visible(tl.x, tl.y, br.x - tl.x, br.y - tl.y);
    visible = visible.Intersect(crc);
    if (visible.dx <= 0 || visible.dy <= 0) {
        return crc;
    }
    return visible;
}

static Point RabDefaultPos(RabBar* bar, int w, int h) {
    Rect crc = RabVisibleCanvasRect(bar->win);
    int margin = DpiScale(bar->hwnd, 12);
    int x = crc.x + (crc.dx - w) / 2;
    int y = crc.y + crc.dy - h - margin;
    return Point(x, y);
}

static Point RabClampPos(RabBar* bar, int x, int y, int w, int h) {
    Rect crc = RabVisibleCanvasRect(bar->win);
    if (crc.dx > w) {
        x = limitValue(x, crc.x, crc.x + crc.dx - w);
    } else {
        x = crc.x + (crc.dx - w) / 2;
    }
    if (crc.dy > h) {
        y = limitValue(y, crc.y, crc.y + crc.dy - h);
    } else {
        y = crc.y + (crc.dy - h) / 2;
    }
    return Point(x, y);
}

static void RabSetVolume(float v, bool save) {
    if (v < 0.f) {
        v = 0.f;
    }
    if (v > 1.f) {
        v = 1.f;
    }
    if (gGlobalPrefs) {
        gGlobalPrefs->readAloudVolume = v;
    }
    TtsSetVolume(v);
    MoAudioSetVolume(v);
    for (RabBar* b : gRabBars) {
        if (!b->hwnd) {
            continue;
        }
        RabUpdateTooltips(b);
        RabRedraw(b);
    }
    if (save) {
        SaveSettings();
    }
}

static void RabSetVolumeFromX(RabBar* bar, int x, bool save) {
    Rect track = RabVolumeTrackRect(bar);
    float t = track.dx > 0 ? (float)(x - track.x) / (float)track.dx : 0.f;
    RabSetVolume(t, save);
}

static void RabToggleVolumeMute() {
    float cur = RabVolume();
    if (cur > 0.01f) {
        gRabVolumeRestore = cur;
        RabSetVolume(0.f, true);
        return;
    }
    float back = gRabVolumeRestore > 0.01f ? gRabVolumeRestore : 1.f;
    RabSetVolume(back, true);
}

static void RabResetPlace(RabBar* bar) {
    bar->userPlaced = false;
    bar->placeX = 0;
    bar->placeY = 0;
    bar->dragging = false;
    bar->dragPending = false;
    bar->volumeDragging = false;
    bar->volumePressIcon = false;
    bar->pressed = -1;
}

static void RabDragMove(RabBar* bar, int screenX, int screenY) {
    RECT wr{};
    GetWindowRect(bar->hwnd, &wr);
    int w = wr.right - wr.left;
    int h = wr.bottom - wr.top;
    int x = bar->dragOriginX + (screenX - bar->dragDownScreen.x);
    int y = bar->dragOriginY + (screenY - bar->dragDownScreen.y);
    Point pos = RabClampPos(bar, x, y, w, h);
    bar->userPlaced = true;
    bar->placeX = pos.x;
    bar->placeY = pos.y;
    SetWindowPos(bar->hwnd, HWND_TOP, pos.x, pos.y, 0, 0, SWP_NOACTIVATE | SWP_NOSIZE);
}

static LRESULT CALLBACK RabWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    RabBar* bar = RabFromHwnd(hwnd);
    if (!bar) {
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    switch (msg) {
        case WM_DPICHANGED: {
            int dpi = RoundUp((int)LOWORD(wp), 4);
            if (dpi < 72) {
                dpi = 96;
            }
            bar->layoutDpi = dpi;
            RECT* prc = (RECT*)lp;
            if (prc) {
                SetWindowPos(hwnd, nullptr, prc->left, prc->top, prc->right - prc->left, prc->bottom - prc->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            if (bar->win) {
                ReadAloudBarUpdate(bar->win);
            }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hwnd, &ps);
            EndPaint(hwnd, &ps);
            RabPresent(bar);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_SETCURSOR: {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            bool canDrag = bar->dragging || RabHitTest(bar, pt.x, pt.y) < 0;
            SetCursor(LoadCursorW(nullptr, canDrag ? IDC_SIZEALL : IDC_ARROW));
            return TRUE;
        }
        case WM_MOUSEMOVE: {
            if (bar->volumeDragging) {
                RabSetVolumeFromX(bar, GET_X_LPARAM(lp), false);
                return 0;
            }
            if (bar->pressed == kRabBtnVolume && bar->volumePressIcon) {
                return 0;
            }
            if (bar->dragPending || bar->dragging) {
                POINT pt{};
                GetCursorPos(&pt);
                int dx = pt.x - bar->dragDownScreen.x;
                int dy = pt.y - bar->dragDownScreen.y;
                if (dx < 0) {
                    dx = -dx;
                }
                if (dy < 0) {
                    dy = -dy;
                }
                int thrX = GetSystemMetrics(SM_CXDRAG);
                int thrY = GetSystemMetrics(SM_CYDRAG);
                if (thrX < 1) {
                    thrX = 4;
                }
                if (thrY < 1) {
                    thrY = 4;
                }
                if (!bar->dragging && dx < thrX && dy < thrY) {
                    RabSetHot(bar, RabHitTest(bar, GET_X_LPARAM(lp), GET_Y_LPARAM(lp)));
                    return 0;
                }
                if (!bar->dragging) {
                    bar->dragging = true;
                    bar->pressed = -1;
                    RabSetHot(bar, -1);
                    RabRedraw(bar);
                }
                RabDragMove(bar, pt.x, pt.y);
                SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                return 0;
            }
            if (!bar->tracking) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
                bar->tracking = true;
            }
            RabSetHot(bar, RabHitTest(bar, GET_X_LPARAM(lp), GET_Y_LPARAM(lp)));
            return 0;
        }
        case WM_MOUSELEAVE:
            bar->tracking = false;
            if (!bar->dragging) {
                RabSetHot(bar, -1);
            }
            return 0;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK: {
            int hit = RabHitTest(bar, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (hit == kRabBtnVolume) {
                Point pt(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
                bar->pressed = hit;
                bar->dragPending = false;
                bar->dragging = false;
                bar->volumePressIcon = RabVolumeIconRect(bar).Contains(pt);
                bar->volumeDragging = !bar->volumePressIcon;
                if (bar->volumeDragging) {
                    float cur = RabVolume();
                    if (cur > 0.05f) {
                        gRabVolumeRestore = cur;
                    }
                    RabSetVolumeFromX(bar, pt.x, false);
                }
                SetCapture(hwnd);
                RabRedraw(bar);
                return 0;
            }
            bar->pressed = hit;
            bar->dragPending = true;
            bar->dragging = false;
            GetCursorPos(&bar->dragDownScreen);
            RECT wr{};
            GetWindowRect(hwnd, &wr);
            MapWindowPoints(HWND_DESKTOP, bar->win->hwndCanvas, (POINT*)&wr, 2);
            bar->dragOriginX = wr.left;
            bar->dragOriginY = wr.top;
            SetCapture(hwnd);
            RabRedraw(bar);
            return 0;
        }
        case WM_LBUTTONUP: {
            int i = bar->pressed;
            bool wasDragging = bar->dragging;
            bool toggleMute = bar->volumePressIcon && !bar->volumeDragging && i == kRabBtnVolume &&
                              RabVolumeIconRect(bar).Contains(Point(GET_X_LPARAM(lp), GET_Y_LPARAM(lp)));
            bool saveVolume = bar->volumeDragging;
            bar->pressed = -1;
            bar->dragging = false;
            bar->dragPending = false;
            bar->volumeDragging = false;
            bar->volumePressIcon = false;
            if (GetCapture() == hwnd) {
                ReleaseCapture();
            }
            RabRedraw(bar);
            if (toggleMute) {
                RabToggleVolumeMute();
            } else if (saveVolume) {
                SaveSettings();
            } else if (!wasDragging && i >= 0 && i != kRabBtnVolume &&
                       i == RabHitTest(bar, GET_X_LPARAM(lp), GET_Y_LPARAM(lp))) {
                RabClick(bar, i);
            }
            return 0;
        }
        case WM_CAPTURECHANGED:
            if ((HWND)lp != hwnd) {
                bool saveVolume = bar->volumeDragging;
                bar->dragging = false;
                bar->dragPending = false;
                bar->volumeDragging = false;
                bar->volumePressIcon = false;
                bar->pressed = -1;
                RabRedraw(bar);
                if (saveVolume) {
                    SaveSettings();
                }
            }
            return 0;
        case WM_MOUSEWHEEL: {
            POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(hwnd, &pt);
            if (RabHitTest(bar, pt.x, pt.y) == kRabBtnVolume) {
                int delta = GET_WHEEL_DELTA_WPARAM(wp);
                float step = delta > 0 ? 0.05f : (delta < 0 ? -0.05f : 0.f);
                if (step != 0.f) {
                    float cur = RabVolume();
                    if (cur > 0.05f) {
                        gRabVolumeRestore = cur;
                    }
                    RabSetVolume(cur + step, true);
                }
                return 0;
            }
            // keep the canvas scrollable with the pointer over the bar
            return SendMessageW(GetParent(hwnd), msg, wp, lp);
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static constexpr const WCHAR* kRabClass = L"SUMATRA_PDF_READ_ALOUD_BAR";

static RabBar* RabForWindow(MainWindow* win, bool create) {
    for (RabBar* b : gRabBars) {
        if (b->win == win) {
            return b;
        }
    }
    if (!create) {
        return nullptr;
    }
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wcex{};
        wcex.cbSize = sizeof(wcex);
        wcex.style = CS_DBLCLKS;
        wcex.lpfnWndProc = RabWndProc;
        wcex.hInstance = GetModuleHandleW(nullptr);
        wcex.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wcex.lpszClassName = kRabClass;
        RegisterClassExW(&wcex);
        registered = true;
    }
    auto bar = new RabBar();
    bar->win = win;
    gRabBars.Append(bar);
    DWORD style = WS_CHILD | WS_CLIPSIBLINGS;
    DWORD exStyle = WS_EX_LAYERED | WS_EX_NOACTIVATE;
    bar->hwnd = CreateWindowExW(exStyle, kRabClass, L"", style, 0, 0, 10, 10, win->hwndCanvas, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
    return bar;
}

static void RabDestroy(RabBar* bar) {
    gRabBars.Remove(bar);
    delete bar->tooltip;
    if (bar->hwnd) {
        DestroyWindow(bar->hwnd);
    }
    if (bar->rateFont) {
        DeleteObject(bar->rateFont);
    }
    for (char*& s : bar->labels) {
        str::FreePtr(&s);
    }
    for (char*& s : bar->tips) {
        str::FreePtr(&s);
    }
    delete bar;
}

static ReadAloudBarSource* RabWantedSource(MainWindow* win) {
    if (!win || win->presentation) {
        return nullptr;
    }
    ReadAloudBarSource* mo = MediaOverlayBarSource();
    ReadAloudBarSource* tts = TextToSpeechBarSource();
    ReadAloudBarSource* pdf = PdfPageAudioBarSource();
    bool moWanted = mo && mo->Wanted(win);
    bool ttsWanted = tts && tts->Wanted(win);
    bool pdfWanted = pdf && pdf->Wanted(win);
    // Whatever is actually playing wins, so the bar matches the sound.
    if (pdfWanted && pdf->IsPlaying(win)) {
        return pdf;
    }
    if (moWanted && mo->IsPlaying(win)) {
        return mo;
    }
    if (ttsWanted && tts->IsPlaying(win)) {
        return tts;
    }
    // A PDF page with embedded audio offers page playback and hides Follow.
    if (pdfWanted) {
        return pdf;
    }
    if (ttsWanted) {
        return tts;
    }
    if (moWanted) {
        return mo;
    }
    return nullptr;
}

void ReadAloudBarUpdate(MainWindow* win) {
    if (!win || !IsMainWindowValid(win) || !win->hwndCanvas) {
        return;
    }
    ReadAloudBarSource* src = RabWantedSource(win);
    RabBar* bar = RabForWindow(win, src != nullptr);
    if (!bar || !bar->hwnd) {
        return;
    }
    if (!src) {
        RabResetPlace(bar);
        if (GetCapture() == bar->hwnd) {
            ReleaseCapture();
        }
        if (IsWindowVisible(bar->hwnd)) {
            ShowWindow(bar->hwnd, SW_HIDE);
            if (RabTraceOn()) {
                logf("rab: bar hidden\n");
            }
        }
        bar->src = nullptr;
        return;
    }
    bool srcChanged = bar->src != src;
    bool changed = srcChanged || bar->fontGeneration != GetUiFontGeneration();
    bar->src = src;
    bool playing = src->IsPlaying(win);
    if (playing != bar->shownPlaying) {
        bar->shownPlaying = playing;
        changed = true;
    }
    for (int i = 0; i < kRabBtnCount; i++) {
        const char* s = RabLabel(bar, i);
        if (!str::Eq(s, bar->labels[i])) {
            str::ReplaceWithCopy(&bar->labels[i], s);
            changed = true;
        }
    }
    Rect crc = RabVisibleCanvasRect(win);
    int margin = DpiScale(bar->hwnd, 12);
    Size sz = RabLayout(bar, crc.dx - 2 * margin);
    // A freshly shown bar always starts at the bottom center. A drag lasts
    // only until the bar is hidden.
    if (!IsWindowVisible(bar->hwnd)) {
        RabResetPlace(bar);
    }
    Point pos =
        bar->userPlaced ? RabClampPos(bar, bar->placeX, bar->placeY, sz.dx, sz.dy) : RabDefaultPos(bar, sz.dx, sz.dy);
    int x = pos.x;
    int y = pos.y;
    RECT wr;
    GetWindowRect(bar->hwnd, &wr);
    MapWindowPoints(HWND_DESKTOP, win->hwndCanvas, (POINT*)&wr, 2);
    bool moved = wr.left != x || wr.top != y || wr.right - wr.left != sz.dx || wr.bottom - wr.top != sz.dy;
    bool canFollow = src->CanFollow(win);
    if (moved) {
        SetWindowPos(bar->hwnd, HWND_TOP, x, y, sz.dx, sz.dy, SWP_NOACTIVATE);
        changed = true;
    }
    if (canFollow != bar->followEnabled) {
        bar->followEnabled = canFollow;
        changed = true;
    }
    if (moved || srcChanged || RabTooltipsChanged(bar)) {
        RabUpdateTooltips(bar);
        changed = true;
        if (RabTraceOn()) {
            StrBuilder s;
            for (int i = 0; i < kRabBtnCount; i++) {
                Rect r = bar->visibleBtn[i] ? bar->btn[i] : Rect();
                s.AppendFmt(" %d:%d,%d,%d,%d", i, r.x, r.y, r.dx, r.dy);
            }
            logf("mo: bar hwnd=%p src=%s follow=%d btns%s\n", bar->hwnd, src->Name(), (int)canFollow, s.Get());
        }
    }
    if (!IsWindowVisible(bar->hwnd)) {
        ShowWindow(bar->hwnd, SW_SHOWNA);
        changed = true;
    }
    if (changed) {
        RabRedraw(bar);
    }
}

void ReadAloudBarOnWindowClosing(MainWindow* win) {
    if (RabBar* bar = RabForWindow(win, false)) {
        RabDestroy(bar);
    }
}
