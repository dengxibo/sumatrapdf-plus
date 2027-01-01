/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/ScopedWin.h"
#include "utils/WinUtil.h"
#include "utils/Dpi.h"

#include "wingui/UIModels.h"

#include "Settings.h"
#include "AppSettings.h"
#include "DocController.h"
#include "EngineBase.h"
#include "EngineAll.h"
#include "GlobalPrefs.h"
#include "DisplayModel.h"
#include "TextSelection.h"
#include "MainWindow.h"
#include "WindowTab.h"
#include "Selection.h"
#include "Commands.h"
#include "Annotation.h"
#include "Translations.h"
#include "Theme.h"
#include "FloatingPopupStyle.h"
#include "SvgIcons.h"
#include "Toolbar.h"
#include "WordLookup.h"
#include "InlineTranslate.h"
#include "SumatraPDF.h"
#include "SelectionToolbar.h"
#include "EbookAnnotations.h"

#define kSelectionToolbarClassName L"SumatraSelectionToolbar"

struct SelectionToolbarButton {
    int cmdId;
    const char* label; // English literal, translated for the hover tip
    TbIcon icon = TbIcon::None;
    bool enabled = true;
    Rect rc;                 // position within the toolbar client area
    bool groupStart = false; // a separator is drawn before it
};

struct SelectionToolbar {
    MainWindow* win = nullptr;
    WindowTab* tab = nullptr; // tab the current selection belongs to
    HWND hwnd = nullptr;
    HFONT font = nullptr;
    bool fontOwned = false;
    int dpi = 0;
    int hotIndex = -1;
    int pressedIndex = -1;
    bool trackingMouse = false;
    Size size;
    Rect lastPlaced; // last screen rect we moved the window to (avoids redundant SetWindowPos)
    HWND tip = nullptr;
    SelectionToolbarButton buttons[kSelectionToolbarMaxButtons];
    int nButtons = 0;
    // Colors for the bubble of the markup tool under the pointer.
    COLORREF swatchColor[9]{};
    const char* swatchName[9]{};
    Rect swatchRc[9]{};
    int nSwatches = 0;
    int hotSwatch = -1;
    int pressedSwatch = -1;
    HWND bubble = nullptr;
    bool bubbleTracking = false;
    int bubbleButton = -1;
    int bubbleCmd = 0;
    AnnotationType bubbleType = AnnotationType::Unknown;
    bool bubbleTailDown = true;
    int bubbleBodyW = 0;
    int bubbleBodyH = 0;
    int bubbleTailH = 0;
    int bubbleTailX = 0;
    int bubbleOriginX = 0;
    int bubbleOriginY = 0;
};

static bool gMarkupColorPending = false;
static COLORREF gMarkupColorPendingValue = 0;

const char* GetKnownColorName(PdfColor c);
PdfColor PdfAnnotationColorFromColorRef(COLORREF c);

static COLORREF OpaqueColor(COLORREF color) {
    return color & 0x00FFFFFF;
}

static void AddMarkupSwatch(SelectionToolbar* tb, COLORREF color) {
    color = OpaqueColor(color);
    for (int i = 0; i < tb->nSwatches; i++) {
        if (tb->swatchColor[i] == color) {
            return;
        }
    }
    if (tb->nSwatches >= dimof(tb->swatchColor)) {
        return;
    }
    const char* known = GetKnownColorName(PdfAnnotationColorFromColorRef(color));
    if (known && str::EqI(known, "Transparent")) {
        known = nullptr;
    }
    int n = tb->nSwatches;
    tb->swatchColor[n] = color;
    tb->swatchName[n] = known;
    tb->nSwatches = n + 1;
}

// Common colors, plus this tool's last color when it is not already one of them.
static void BuildToolSwatches(SelectionToolbar* tb, AnnotationType type) {
    tb->nSwatches = 0;
    AddMarkupSwatch(tb, RGB(255, 255, 0));
    AddMarkupSwatch(tb, RGB(0, 255, 0));
    AddMarkupSwatch(tb, RGB(0, 0, 255));
    AddMarkupSwatch(tb, RGB(255, 0, 0));
    if (type != AnnotationType::Unknown) {
        AddMarkupSwatch(tb, MarkupColorOrDefault(type));
    }
}

static AnnotationType MarkupTypeFromCmd(int cmdId) {
    switch (cmdId) {
        case CmdCreateAnnotHighlight:
            return AnnotationType::Highlight;
        case CmdCreateAnnotUnderline:
            return AnnotationType::Underline;
        case CmdCreateAnnotSquiggly:
            return AnnotationType::Squiggly;
        case CmdCreateAnnotStrikeOut:
            return AnnotationType::StrikeOut;
        case CmdCreateCover:
            return AnnotationType::Cover;
        default:
            return AnnotationType::Unknown;
    }
}

bool SelectionToolbarConsumeMarkupColor(COLORREF* out) {
    if (!gMarkupColorPending) {
        return false;
    }
    gMarkupColorPending = false;
    if (out) {
        *out = gMarkupColorPendingValue;
    }
    return true;
}

// ---------------------------------------------------------------------------
// configurable button list (Annotations [ SelectionToolbarButtons ], edited
// in Settings -> Interface)

// Factory order; also the default value of the setting. Keep in sync with
// the table below and with cmd/gen-settings.ts.
static const char* const kSelectionToolbarDefaultOrder =
    "CmdCopySelection|CmdLookupSelection|CmdTranslateSelection|CmdAnalyzeSelectionWithDoubao|"
    "CmdReadAloudSelection|CmdCreateAnnotHighlight|CmdCreateAnnotUnderline|CmdCreateAnnotSquiggly|"
    "CmdCreateAnnotStrikeOut|CmdCreateCover";

static const SelectionToolbarButtonDef gSelectionToolbarDefs[] = {
    {CmdCopySelection, "CmdCopySelection", "Copy", TbIcon::SelCopy, 0},
    {CmdLookupSelection, "CmdLookupSelection", "Look Up", TbIcon::SelLookup, 1},
    {CmdTranslateSelection, "CmdTranslateSelection", "Translate", TbIcon::Dictionary, 1},
    {CmdAnalyzeSelectionWithDoubao, "CmdAnalyzeSelectionWithDoubao", "Ask AI", TbIcon::SidebarAi, 1},
    {CmdReadAloudSelection, "CmdReadAloudSelection", "Read Aloud", TbIcon::SelSpeak, 1},
    {CmdCreateAnnotHighlight, "CmdCreateAnnotHighlight", "Highlight", TbIcon::SelHighlight, 2},
    {CmdCreateAnnotUnderline, "CmdCreateAnnotUnderline", "Underline", TbIcon::SelUnderline, 2},
    {CmdCreateAnnotSquiggly, "CmdCreateAnnotSquiggly", "Squiggly", TbIcon::SelSquiggly, 2},
    {CmdCreateAnnotStrikeOut, "CmdCreateAnnotStrikeOut", "Strike Out", TbIcon::SelStrikeOut, 2},
    {CmdCreateCover, "CmdCreateCover", "Cover", TbIcon::SelCover, 2},
};

const SelectionToolbarButtonDef* GetSelectionToolbarButtonDefs(int& countOut) {
    countOut = dimof(gSelectionToolbarDefs);
    return gSelectionToolbarDefs;
}

const char* GetSelectionToolbarDefaultOrder() {
    return kSelectionToolbarDefaultOrder;
}

const SelectionToolbarButtonDef* FindSelectionToolbarDef(int cmdId) {
    for (auto& def : gSelectionToolbarDefs) {
        if (def.cmdId == cmdId) {
            return &def;
        }
    }
    return nullptr;
}

// Split a "|"-separated command-name list: unknown or duplicated names are
// dropped, order is preserved, results capped at kSelectionToolbarMaxButtons.
// When namesOut is given it receives the kept (trimmed) name spellings.
static void ResolveSelectionToolbarList(const char* list, Vec<int>& idsOut, Vec<char*>* namesOut) {
    idsOut.Reset();
    if (namesOut) {
        namesOut->Reset();
    }
    const char* p = list ? list : "";
    while (*p) {
        const char* end = str::FindChar(p, '|');
        const char* tokEnd = end ? end : p + strlen(p);
        StrBuilder tok;
        tok.Append(p, tokEnd - p);
        p = end ? end + 1 : tokEnd;
        char* name = str::Dup(tok.Get());
        str::TrimWSInPlace(name, str::TrimOpt::Both);
        if (!*name) {
            str::Free(name);
            continue;
        }
        int cmdId = GetCommandIdByName(name);
        if (cmdId < 0) {
            str::Free(name);
            continue;
        }
        bool dup = false;
        for (int seen : idsOut) {
            if (seen == cmdId) {
                dup = true;
                break;
            }
        }
        if (dup) {
            str::Free(name);
            continue;
        }
        idsOut.Append(cmdId);
        if (namesOut) {
            namesOut->Append(name);
        } else {
            str::Free(name);
        }
        if (idsOut.Size() >= kSelectionToolbarMaxButtons) {
            break;
        }
    }
}

int ParseSelectionToolbarOrder(const char* list, int** idsOut) {
    Vec<int> ids;
    ResolveSelectionToolbarList(list, ids, nullptr);
    int n = ids.Size();
    *idsOut = nullptr;
    if (n > 0) {
        *idsOut = (int*)malloc(n * sizeof(int));
        if (*idsOut) {
            memcpy(*idsOut, ids.LendData(), n * sizeof(int));
        } else {
            n = 0;
        }
    }
    return n;
}

char* SerializeSelectionToolbarOrder(const int* ids, int nIds) {
    StrBuilder out;
    for (int i = 0; i < nIds; i++) {
        auto* def = FindSelectionToolbarDef(ids[i]);
        if (!def) {
            continue;
        }
        if (out.size() > 0) {
            out.AppendChar('|');
        }
        out.Append(def->cmdName);
    }
    return str::Dup(out.Get());
}

char* SanitizeSelectionToolbarButtons(const char* list) {
    Vec<int> ids;
    Vec<char*> names;
    ResolveSelectionToolbarList(list, ids, &names);
    StrBuilder out;
    for (size_t i = 0; i < names.size(); i++) {
        if (i > 0) {
            out.AppendChar('|');
        }
        out.Append(names[i]);
    }
    for (auto* name : names) {
        str::Free(name);
    }
    return str::Dup(out.Get());
}

// The buttons follow the configured order from the settings dialog. The old
// hardcoded availability rules still apply on top of it: Translate and Ask AI
// are omitted when their feature is disabled, Look Up is grayed without a
// dictionary, annotation buttons are omitted when the document cannot be
// annotated, and Cover when the document doesn't support cover annotations.
static void InitButtons(SelectionToolbar* tb, MainWindow* win) {
    tb->nButtons = 0;
    int* order = nullptr;
    int nOrder = ParseSelectionToolbarOrder(gGlobalPrefs->annotations.selectionToolbarButtons, &order);
    DisplayModel* dm = win->AsFixed();
    EngineBase* engine = dm ? dm->GetEngine() : nullptr;
    bool canAnnotate = (engine && EngineSupportsAnnotations(engine)) || EbookAnnotationsSupported(win->CurrentTab());
    int lastGroup = -1;
    for (int i = 0; i < nOrder && tb->nButtons < kSelectionToolbarMaxButtons; i++) {
        auto* def = FindSelectionToolbarDef(order[i]);
        if (!def) {
            continue;
        }
        bool enabled = true;
        if (def->cmdId == CmdLookupSelection) {
            enabled = CanLookupSelectionInTab(win->CurrentTab());
        } else if (def->cmdId == CmdReadAloudSelection) {
            enabled = HasPermission(Perm::CopySelection);
        } else if (def->cmdId == CmdTranslateSelection) {
            if (!gGlobalPrefs->enableInlineTranslate) {
                continue;
            }
        } else if (def->cmdId == CmdAnalyzeSelectionWithDoubao) {
            if (!gGlobalPrefs->enableAskAI) {
                continue;
            }
        } else if (def->cmdId == CmdCreateCover) {
            if (!CoverAnnotationsSupported(win->CurrentTab())) {
                continue;
            }
        } else if (def->group == 2) {
            if (!canAnnotate) {
                continue;
            }
        }
        bool sep = tb->nButtons > 0 && def->group != lastGroup;
        tb->buttons[tb->nButtons++] = {def->cmdId, def->label, def->icon, enabled, {}, sep};
        lastGroup = def->group;
    }
    free(order);
}

constexpr int kIcon = 20;    // glyph inside each button
constexpr int kBtnPad = 5;   // padding around the glyph
constexpr int kMargin = 5;   // margin around the row of buttons
constexpr int kBtnGap = 6;   // gap between buttons
constexpr int kGroupGap = 4; // space on each side of a group separator
// compact variant of the dictionary popup chrome (same palette, smaller scale)
constexpr int kToolbarCornerRadius = 10;
constexpr int kToolbarButtonRadius = 6;
constexpr int kToolbarFontPct = 108;

static HFONT CreateScaledFontFrom(HFONT base, int pct) {
    if (!base) {
        return nullptr;
    }
    LOGFONTW lf{};
    GetObjectW(base, sizeof(lf), &lf);
    lf.lfHeight = MulDiv(lf.lfHeight, pct, 100);
    return CreateFontIndirectW(&lf);
}

static TempStr ToolbarButtonLabelTemp(const SelectionToolbarButton& button) {
    TempStr label = str::ReplaceTemp(_TRA(button.label), "(&T)", "");
    return str::ReplaceTemp(label, "&", "");
}

static TempStr ToolbarTipTemp(const SelectionToolbarButton& button) {
    TempStr label = ToolbarButtonLabelTemp(button);
    if (MarkupTypeFromCmd(button.cmdId) == AnnotationType::Unknown) {
        return label;
    }
    return str::FormatTemp("%s\n%s", label, _TRA("Right-click to restore the default color"));
}

static bool IsActivelySelecting(MainWindow* win) {
    MouseAction ma = win->mouseAction;
    return ma == MouseAction::Selecting || ma == MouseAction::SelectingText;
}

static int SelPx(const SelectionToolbar* tb, int x) {
    int dpi = 96;
    if (tb && tb->dpi >= 72) {
        dpi = tb->dpi;
    } else if (tb && tb->hwnd) {
        dpi = DpiGet(tb->hwnd);
    }
    return MulDiv(x, dpi, 96);
}

static void ApplyToolbarDpi(SelectionToolbar* tb, int dpi) {
    if (!tb || dpi < 72 || (tb->dpi == dpi && tb->font)) {
        return;
    }
    if (tb->fontOwned && tb->font) {
        DeleteObject(tb->font);
        tb->font = nullptr;
    }
    tb->dpi = dpi;
    tb->fontOwned = false;
    HFONT base = GetAppFontForDpi(dpi);
    tb->font = CreateScaledFontFrom(base, kToolbarFontPct);
    tb->fontOwned = tb->font && tb->font != base;
    if (!tb->font) {
        tb->font = base;
    }
}

static void LayoutToolbar(SelectionToolbar* tb) {
    int margin = SelPx(tb, kMargin);
    int gap = SelPx(tb, kBtnGap);
    int side = SelPx(tb, kIcon + kBtnPad * 2);
    int groupGap = SelPx(tb, kGroupGap);
    int x = margin;
    auto place = [&](Rect& rc, bool groupStart) {
        if (groupStart) {
            // gap already added after the previous cell; separator line is 1px
            x += groupGap * 2 + 1 - gap;
        }
        rc = Rect(x, margin, side, side);
        x += side + gap;
    };
    for (int i = 0; i < tb->nButtons; i++) {
        place(tb->buttons[i].rc, tb->buttons[i].groupStart);
    }
    int cells = tb->nButtons;
    if (cells > 0) {
        x -= gap;
    }
    int bar = cells > 0 ? side : 0;
    tb->size = Size(x + margin, bar + 2 * margin);
}

static int ButtonFromPoint(SelectionToolbar* tb, int x, int y) {
    Point pt(x, y);
    for (int i = 0; i < tb->nButtons; i++) {
        if (tb->buttons[i].rc.Contains(pt)) {
            return i;
        }
    }
    return -1;
}

static int SwatchFromPoint(SelectionToolbar* tb, int x, int y) {
    Point pt(x, y);
    for (int i = 0; i < tb->nSwatches; i++) {
        if (tb->swatchRc[i].Contains(pt)) {
            return i;
        }
    }
    return -1;
}

static Gdiplus::Color SwatchGdipColor(COLORREF col) {
    return Gdiplus::Color(255, GetRValue(col), GetGValue(col), GetBValue(col));
}

// The pigment stays one size. Selection is a ring outside it, with a band of the
// bubble surface between them, and every color uses that same ring. A hairline
// follows the pigment's own lightness so yellow still has an edge on a light card.
static void DrawColorWell(Gdiplus::Graphics& g, const Rect& cell, float pigment, COLORREF fill, bool selected, bool hot,
                          bool pressed, COLORREF surface) {
    float cx = cell.x + cell.dx * 0.5f;
    float cy = cell.y + cell.dy * 0.5f;
    float d = pigment;
    if (pressed) {
        d *= 0.94f;
    } else if (hot && !selected) {
        d *= 1.06f;
    }
    auto disc = [&](float diameter, const Gdiplus::Color& color) {
        Gdiplus::SolidBrush brush(color);
        g.FillEllipse(&brush, cx - diameter * 0.5f, cy - diameter * 0.5f, diameter, diameter);
    };
    if (!selected && (hot || pressed)) {
        float halo = d * (pressed ? 1.28f : 1.36f);
        float tone = pressed ? 0.22f : 0.13f;
        disc(halo, SwatchGdipColor(BlendFloatingPopupColors(surface, FloatingPopupTextColor(), tone)));
    }
    if (selected) {
        float gap = d * 0.12f;
        float ringW = d * 0.08f;
        COLORREF ring = BlendFloatingPopupColors(surface, FloatingPopupTextColor(), 0.55f);
        disc(d + (gap + ringW) * 2.f, SwatchGdipColor(ring));
        disc(d + gap * 2.f, SwatchGdipColor(surface));
    }
    disc(d, SwatchGdipColor(fill));
    int luma = (GetRValue(fill) * 54 + GetGValue(fill) * 183 + GetBValue(fill) * 19) >> 8;
    Gdiplus::Color hair = luma >= 168 ? Gdiplus::Color(46, 0, 0, 0) : Gdiplus::Color(42, 255, 255, 255);
    Gdiplus::Pen edge(hair, 1.f);
    g.DrawEllipse(&edge, cx - d * 0.5f, cy - d * 0.5f, d, d);
}

static void PaintToolbar(SelectionToolbar* tb, HDC hdc) {
    HWND hwnd = tb->hwnd;
    Rect rc = ClientRect(hwnd);
    COLORREF bgCol = FloatingPopupBg();
    COLORREF borderCol = FloatingPopupBorderColor();
    COLORREF textCol = FloatingPopupTextColor();
    COLORREF mutedCol = FloatingPopupMutedTextColor();
    COLORREF hoverBg = FloatingPopupHoverBg(bgCol);
    int cornerRadius = SelPx(tb, kToolbarCornerRadius);
    int btnRadius = SelPx(tb, kToolbarButtonRadius);

    FillFloatingPopupRoundedRect(hdc, rc, cornerRadius, bgCol);
    StrokeFloatingPopupRoundedRect(hdc, rc, cornerRadius, borderCol);

    COLORREF sepCol = FloatingPopupSeparatorColor();
    int sepInset = SelPx(tb, 6);
    for (int i = 0; i < tb->nButtons; i++) {
        SelectionToolbarButton& b = tb->buttons[i];
        if (b.groupStart) {
            int sx = b.rc.x - SelPx(tb, kGroupGap) - 1;
            RECT line{sx, b.rc.y + sepInset, sx + 1, b.rc.y + b.rc.dy - sepInset};
            ScopedGdiObj<HBRUSH> sepBr(CreateSolidBrush(sepCol));
            FillRect(hdc, &line, sepBr);
        }
        bool isHot = b.enabled && (i == tb->hotIndex);
        bool isPressed = b.enabled && (i == tb->pressedIndex);
        COLORREF btnBg = bgCol;
        if (isPressed) {
            btnBg = FloatingToolButtonPressedBg();
        } else if (isHot) {
            btnBg = hoverBg;
        }
        if (isHot || isPressed) {
            FillFloatingPopupRoundedRect(hdc, b.rc, btnRadius, btnBg);
        }
        int icon = SelPx(tb, kIcon);
        Rect glyph(b.rc.x + (b.rc.dx - icon) / 2, b.rc.y + (b.rc.dy - icon) / 2, icon, icon);
        DrawSvgIcon(hdc, glyph, b.icon, b.enabled ? textCol : mutedCol, btnBg);
    }
}

static void UpdateSelectionTip(SelectionToolbar* tb, int idx) {
    if (!tb->tip && tb->hwnd) {
        tb->tip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
                                  CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, tb->hwnd, nullptr,
                                  GetModuleHandle(nullptr), nullptr);
        if (tb->tip) {
            ThemeTooltip(tb->tip);
            TOOLINFOW info{};
            info.cbSize = sizeof(info);
            info.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
            info.hwnd = tb->hwnd;
            info.uId = (UINT_PTR)tb->hwnd;
            info.lpszText = const_cast<WCHAR*>(L"");
            SendMessageW(tb->tip, TTM_ADDTOOLW, 0, (LPARAM)&info);
            SendMessageW(tb->tip, TTM_SETMAXTIPWIDTH, 0, 240);
        }
    }
    if (!tb->tip) {
        return;
    }
    const char* text = "";
    if (idx >= 0 && idx < tb->nButtons) {
        text = ToolbarTipTemp(tb->buttons[idx]);
    }
    TOOLINFOW info{};
    info.cbSize = sizeof(info);
    info.hwnd = tb->hwnd;
    info.uId = (UINT_PTR)tb->hwnd;
    info.lpszText = (WCHAR*)ToWStrTemp(text);
    SendMessageW(tb->tip, TTM_UPDATETIPTEXTW, 0, (LPARAM)&info);
    if (!text || !text[0]) {
        SendMessageW(tb->tip, TTM_POP, 0, 0);
    }
}

constexpr int kBubbleTailHalf = 7;
// Page left visible between the bubble and the toolbar. The point crosses it.
constexpr int kBubbleAir = 6;
// Same padding, cell, gap, and corner as the selection toolbar, so the bubble
// sits at the same height and the edge stays a hairline.
constexpr int kBubblePadX = kMargin;
constexpr int kBubblePadY = kMargin;
constexpr int kBubbleSlot = kIcon + kBtnPad * 2;
constexpr int kBubbleGap = kBtnGap;
constexpr int kBubbleWell = 16;
constexpr UINT_PTR kBubbleHideTimerId = 0x5E2;
constexpr UINT kBubbleHideDelayMs = 180;
constexpr const WCHAR* kColorBubbleClassName = L"SumatraSelectionColorBubble";

static void HideColorBubble(SelectionToolbar* tb);
static void ShowColorBubble(SelectionToolbar* tb, int buttonIndex);
static void PresentColorBubble(SelectionToolbar* tb);
static LRESULT CALLBACK WndProcColorBubble(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

static void AddColorBubblePath(Gdiplus::GraphicsPath& path, float l, float t, float w, float h, float arc, float tipX,
                               float tipY, float half, bool tailDown) {
    float r = l + w;
    float b = t + h;
    float d = arc;
    if (d > h - 1.f) {
        d = h - 1.f;
    }
    if (d > w - 1.f) {
        d = w - 1.f;
    }
    float corner = d * 0.5f;
    if (tailDown) {
        path.AddArc(l, t, d, d, 180, 90);
        path.AddArc(r - d, t, d, d, 270, 90);
        path.AddArc(r - d, b - d, d, d, 0, 90);
        path.AddLine(r - corner, b, tipX + half, b);
        path.AddLine(tipX + half, b, tipX, tipY);
        path.AddLine(tipX, tipY, tipX - half, b);
        path.AddLine(tipX - half, b, l + corner, b);
        path.AddArc(l, b - d, d, d, 90, 90);
    } else {
        path.AddArc(l, t, d, d, 180, 90);
        path.AddLine(l + corner, t, tipX - half, t);
        path.AddLine(tipX - half, t, tipX, tipY);
        path.AddLine(tipX, tipY, tipX + half, t);
        path.AddLine(tipX + half, t, r - corner, t);
        path.AddArc(r - d, t, d, d, 270, 90);
        path.AddArc(r - d, b - d, d, d, 0, 90);
        path.AddArc(l, b - d, d, d, 90, 90);
    }
    path.CloseFigure();
}

static void PaintColorBubble(SelectionToolbar* tb, HDC hdc) {
    float l = (float)tb->bubbleOriginX;
    float t = (float)tb->bubbleOriginY;
    float tipX = (float)tb->bubbleTailX;
    float tipY =
        tb->bubbleTailDown ? t + (float)tb->bubbleBodyH + (float)tb->bubbleTailH - 1.f : t - (float)tb->bubbleTailH;
    float half = (float)SelPx(tb, kBubbleTailHalf);
    // Toolbar corners use this value as the arc box, not as a doubled radius.
    float arc = (float)SelPx(tb, kToolbarCornerRadius);
    Gdiplus::GraphicsPath path;
    AddColorBubblePath(path, l, t, (float)tb->bubbleBodyW, (float)tb->bubbleBodyH, arc, tipX, tipY, half,
                       tb->bubbleTailDown);

    COLORREF bg = FloatingPopupBg();
    COLORREF border = FloatingPopupBorderColor();
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::SolidBrush fill(SwatchGdipColor(bg));
    g.FillPath(&fill, &path);
    Gdiplus::Pen edge(SwatchGdipColor(border), 1.f);
    edge.SetLineJoin(Gdiplus::LineJoinMiter);
    g.DrawPath(&edge, &path);

    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    float pigment = (float)SelPx(tb, kBubbleWell);
    COLORREF current = MarkupColorOrDefault(tb->bubbleType);
    for (int s = 0; s < tb->nSwatches; s++) {
        bool marked = OpaqueColor(tb->swatchColor[s]) == OpaqueColor(current);
        DrawColorWell(g, tb->swatchRc[s], pigment, tb->swatchColor[s], marked, s == tb->hotSwatch,
                      s == tb->pressedSwatch, bg);
    }
}

static void ApplyColorBubbleRgn(SelectionToolbar* tb) {
    if (!tb || !tb->bubble) {
        return;
    }
    int arc = SelPx(tb, kToolbarCornerRadius);
    int x = tb->bubbleOriginX;
    int y = tb->bubbleOriginY;
    HRGN body = CreateRoundRectRgn(x, y, x + tb->bubbleBodyW + 1, y + tb->bubbleBodyH + 1, arc, arc);
    int half = SelPx(tb, kBubbleTailHalf);
    POINT pts[3];
    if (tb->bubbleTailDown) {
        int base = y + tb->bubbleBodyH;
        pts[0] = {tb->bubbleTailX - half, base};
        pts[1] = {tb->bubbleTailX + half, base};
        pts[2] = {tb->bubbleTailX, base + tb->bubbleTailH - 1};
    } else {
        pts[0] = {tb->bubbleTailX - half, y};
        pts[1] = {tb->bubbleTailX + half, y};
        pts[2] = {tb->bubbleTailX, y - tb->bubbleTailH};
    }
    HRGN tail = CreatePolygonRgn(pts, 3, WINDING);
    if (body && tail) {
        CombineRgn(body, body, tail, RGN_OR);
    }
    if (tail) {
        DeleteObject(tail);
    }
    if (!body || !SetWindowRgn(tb->bubble, body, FALSE)) {
        DeleteObject(body);
    }
}

static void PresentColorBubble(SelectionToolbar* tb) {
    if (!tb || !tb->bubble) {
        return;
    }
    RedrawWindow(tb->bubble, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
}

static void HideColorBubble(SelectionToolbar* tb) {
    if (!tb) {
        return;
    }
    if (tb->hwnd) {
        KillTimer(tb->hwnd, kBubbleHideTimerId);
    }
    if (tb->bubble) {
        KillTimer(tb->bubble, kBubbleHideTimerId);
        if (IsWindowVisible(tb->bubble)) {
            ShowWindow(tb->bubble, SW_HIDE);
        }
    }
    tb->bubbleButton = -1;
    tb->bubbleCmd = 0;
    tb->bubbleType = AnnotationType::Unknown;
    tb->hotSwatch = -1;
    tb->pressedSwatch = -1;
    tb->bubbleTracking = false;
}

static void ScheduleColorBubbleHide(SelectionToolbar* tb) {
    if (!tb || !tb->bubble || !IsWindowVisible(tb->bubble)) {
        return;
    }
    SetTimer(tb->bubble, kBubbleHideTimerId, kBubbleHideDelayMs, nullptr);
}

static bool ColorBubbleStillPointed(SelectionToolbar* tb) {
    if (!tb || !tb->hwnd) {
        return false;
    }
    POINT pt{};
    if (!GetCursorPos(&pt)) {
        return false;
    }
    HWND under = WindowFromPoint(pt);
    if (tb->bubble && under == tb->bubble) {
        return true;
    }
    if (under != tb->hwnd || tb->bubbleButton < 0) {
        return false;
    }
    POINT client = pt;
    ScreenToClient(tb->hwnd, &client);
    return ButtonFromPoint(tb, client.x, client.y) == tb->bubbleButton;
}

static void EnsureColorBubble(SelectionToolbar* tb) {
    // Owned by the frame, not the toolbar. Hiding the toolbar must not bring the
    // bubble back the next time the toolbar is shown.
    if (!tb || !tb->win || tb->bubble) {
        return;
    }
    static bool registered = false;
    if (!registered) {
        WNDCLASSEX wcex{};
        FillWndClassEx(wcex, kColorBubbleClassName, WndProcColorBubble);
        wcex.hCursor = LoadCursor(nullptr, IDC_ARROW);
        RegisterClassEx(&wcex);
        registered = true;
    }
    tb->bubble = CreateWindowEx(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kColorBubbleClassName, nullptr, WS_POPUP, 0, 0, 0,
                                0, tb->win->hwndFrame, nullptr, GetModuleHandle(nullptr), tb);
}

static void ShowColorBubble(SelectionToolbar* tb, int buttonIndex) {
    if (!tb || !tb->hwnd || !tb->win || buttonIndex < 0 || buttonIndex >= tb->nButtons) {
        return;
    }
    AnnotationType type = MarkupTypeFromCmd(tb->buttons[buttonIndex].cmdId);
    if (type == AnnotationType::Unknown) {
        return;
    }
    BuildToolSwatches(tb, type);
    if (tb->nSwatches <= 0) {
        return;
    }
    int padX = SelPx(tb, kBubblePadX);
    int padY = SelPx(tb, kBubblePadY);
    int slot = SelPx(tb, kBubbleSlot);
    int gap = SelPx(tb, kBubbleGap);
    int bodyW = padX * 2 + tb->nSwatches * slot + (tb->nSwatches - 1) * gap;
    int bodyH = padY * 2 + slot;
    Rect btnScreen = MapLtrClientRectToScreen(tb->hwnd, tb->buttons[buttonIndex].rc);
    int anchorX = btnScreen.x + btnScreen.dx / 2;
    RECT barWnd{};
    GetWindowRect(tb->hwnd, &barWnd);
    int air = SelPx(tb, kBubbleAir);
    // The tip meets the button. The bubble body stays a gap above the toolbar.
    int tipScreen = btnScreen.y + 1;
    int bodyEdge = barWnd.top - air;
    int tailH = tipScreen - bodyEdge + 1;
    int minTail = SelPx(tb, 8);
    if (tailH < minTail) {
        tailH = minTail;
        bodyEdge = tipScreen - tailH + 1;
    }
    Rect canvasScreen = MapLtrClientRectToScreen(tb->win->hwndCanvas, tb->win->canvasRc);
    int spaceAbove = barWnd.top - canvasScreen.y;
    int spaceBelow = canvasScreen.y + canvasScreen.dy - barWnd.bottom;
    int cardH = bodyH + tailH;
    bool above = spaceAbove >= cardH || spaceAbove >= spaceBelow;
    int bodyScreenX = anchorX - bodyW / 2;
    int minX = canvasScreen.x;
    int maxX = canvasScreen.x + canvasScreen.dx - bodyW;
    if (maxX < minX) {
        bodyScreenX = minX;
    } else {
        if (bodyScreenX < minX) {
            bodyScreenX = minX;
        }
        if (bodyScreenX > maxX) {
            bodyScreenX = maxX;
        }
    }
    int tailInBody = anchorX - bodyScreenX;
    int inset = SelPx(tb, kToolbarCornerRadius) / 2 + SelPx(tb, kBubbleTailHalf) + 1;
    if (bodyW - inset < inset) {
        tailInBody = bodyW / 2;
    } else {
        if (tailInBody < inset) {
            tailInBody = inset;
        }
        if (tailInBody > bodyW - inset) {
            tailInBody = bodyW - inset;
        }
    }
    bool placeAbove = above;
    if (!placeAbove) {
        tipScreen = btnScreen.y + btnScreen.dy - 1;
        bodyEdge = barWnd.bottom + air;
        tailH = bodyEdge - tipScreen;
        if (tailH < minTail) {
            tailH = minTail;
            bodyEdge = tipScreen + tailH;
        }
    }
    int originX = 0;
    int originY = placeAbove ? 0 : tailH;
    int winW = bodyW;
    int winH = bodyH + tailH;
    int tipClientX = tailInBody;
    int tipClientY = placeAbove ? bodyH + tailH - 1 : 0;
    // Keep the card where it was clamped. The tail points at the button until a corner stops it.
    int x = bodyScreenX - originX;
    int y = placeAbove ? bodyEdge - bodyH : tipScreen;
    int sx = originX + padX;
    int sy = originY + padY;
    for (int s = 0; s < tb->nSwatches; s++) {
        tb->swatchRc[s] = Rect(sx, sy, slot, slot);
        sx += slot + gap;
    }
    if (tb->bubbleButton != buttonIndex) {
        tb->hotSwatch = -1;
        tb->pressedSwatch = -1;
    }
    bool shapeChanged = tb->bubbleTailDown != above || tb->bubbleBodyW != bodyW || tb->bubbleBodyH != bodyH ||
                        tb->bubbleTailH != tailH || tb->bubbleTailX != tipClientX || tb->bubbleOriginY != originY;
    tb->bubbleButton = buttonIndex;
    tb->bubbleCmd = tb->buttons[buttonIndex].cmdId;
    tb->bubbleType = type;
    tb->bubbleTailDown = above;
    tb->bubbleBodyW = bodyW;
    tb->bubbleBodyH = bodyH;
    tb->bubbleTailH = tailH;
    tb->bubbleTailX = tipClientX;
    tb->bubbleOriginX = originX;
    tb->bubbleOriginY = originY;
    EnsureColorBubble(tb);
    if (!tb->bubble) {
        return;
    }
    bool wasVisible = IsWindowVisible(tb->bubble);
    SetWindowPos(tb->bubble, HWND_TOP, x, y, winW, winH, SWP_NOACTIVATE | SWP_NOREDRAW);
    if (shapeChanged || !wasVisible) {
        ApplyColorBubbleRgn(tb);
    }
    if (!wasVisible) {
        ShowWindow(tb->bubble, SW_SHOWNOACTIVATE);
    }
    PresentColorBubble(tb);
    if (tb->tip) {
        SendMessageW(tb->tip, TTM_POP, 0, 0);
    }
}

static LRESULT CALLBACK WndProcColorBubble(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    SelectionToolbar* tb = nullptr;
    if (msg == WM_NCCREATE) {
        LPCREATESTRUCT cs = reinterpret_cast<LPCREATESTRUCT>(lp);
        tb = reinterpret_cast<SelectionToolbar*>(cs->lpCreateParams);
        SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(tb));
        return DefWindowProc(hwnd, msg, wp, lp);
    }
    tb = reinterpret_cast<SelectionToolbar*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
    if (!tb) {
        return DefWindowProc(hwnd, msg, wp, lp);
    }
    switch (msg) {
        case WM_ERASEBKGND:
            return TRUE;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_NCHITTEST: {
            POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(hwnd, &pt);
            if (SwatchFromPoint(tb, pt.x, pt.y) >= 0) {
                return HTCLIENT;
            }
            Rect card(tb->bubbleOriginX, tb->bubbleOriginY, tb->bubbleBodyW, tb->bubbleBodyH);
            if (tb->bubbleTailDown) {
                card.dy += tb->bubbleTailH;
            } else {
                card.y -= tb->bubbleTailH;
                card.dy += tb->bubbleTailH;
            }
            if (card.Contains(Point(pt.x, pt.y))) {
                return HTCLIENT;
            }
            return HTTRANSPARENT;
        }
        case WM_MOUSEMOVE: {
            int sw = SwatchFromPoint(tb, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (sw != tb->hotSwatch) {
                tb->hotSwatch = sw;
                PresentColorBubble(tb);
            }
            if (!tb->bubbleTracking) {
                TRACKMOUSEEVENT tme{};
                tme.cbSize = sizeof(tme);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hwnd;
                TrackMouseEvent(&tme);
                tb->bubbleTracking = true;
            }
            KillTimer(hwnd, kBubbleHideTimerId);
            return 0;
        }
        case WM_MOUSELEAVE:
            tb->bubbleTracking = false;
            tb->hotSwatch = -1;
            PresentColorBubble(tb);
            ScheduleColorBubbleHide(tb);
            return 0;
        case WM_LBUTTONDOWN: {
            int sw = SwatchFromPoint(tb, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            tb->pressedSwatch = sw;
            PresentColorBubble(tb);
            return 0;
        }
        case WM_LBUTTONUP: {
            int sw = SwatchFromPoint(tb, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            int pressed = tb->pressedSwatch;
            tb->pressedSwatch = -1;
            if (sw >= 0 && sw == pressed && sw < tb->nSwatches && tb->bubbleType != AnnotationType::Unknown) {
                COLORREF color = tb->swatchColor[sw];
                AnnotationType type = tb->bubbleType;
                int cmd = tb->bubbleCmd;
                MainWindow* win = tb->win;
                RememberMarkupColor(type, color);
                gMarkupColorPending = true;
                gMarkupColorPendingValue = color;
                HideSelectionToolbar(win);
                if (win) {
                    HwndPostCommand(win->hwndFrame, cmd, 0);
                }
            }
            return 0;
        }
        case WM_TIMER:
            if (wp == kBubbleHideTimerId) {
                KillTimer(hwnd, kBubbleHideTimerId);
                if (!ColorBubbleStillPointed(tb)) {
                    HideColorBubble(tb);
                }
            }
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            DoubleBuffer buffer(hwnd, ClientRect(hwnd));
            PaintColorBubble(tb, buffer.GetDC());
            buffer.Flush(hdc, &ps.rcPaint);
            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static void TrackMouseLeave(SelectionToolbar* tb) {
    if (tb->trackingMouse) {
        return;
    }
    TRACKMOUSEEVENT tme{};
    tme.cbSize = sizeof(tme);
    tme.dwFlags = TME_LEAVE;
    tme.hwndTrack = tb->hwnd;
    TrackMouseEvent(&tme);
    tb->trackingMouse = true;
}

static LRESULT CALLBACK WndProcSelectionToolbar(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    SelectionToolbar* tb;
    if (msg == WM_NCCREATE) {
        LPCREATESTRUCT cs = reinterpret_cast<LPCREATESTRUCT>(lp);
        tb = reinterpret_cast<SelectionToolbar*>(cs->lpCreateParams);
        tb->hwnd = hwnd;
        SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(tb));
        return DefWindowProc(hwnd, msg, wp, lp);
    }
    tb = reinterpret_cast<SelectionToolbar*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
    if (!tb) {
        return DefWindowProc(hwnd, msg, wp, lp);
    }

    switch (msg) {
        case WM_ERASEBKGND:
            return TRUE;

        case WM_DPICHANGED: {
            int dpi = RoundUp((int)LOWORD(wp), 4);
            if (dpi < 72) {
                dpi = 96;
            }
            ApplyToolbarDpi(tb, dpi);
            LayoutToolbar(tb);
            SetWindowPos(hwnd, nullptr, 0, 0, tb->size.dx, tb->size.dy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            UpdateFloatingPopupWindowRgn(hwnd, SelPx(tb, kToolbarCornerRadius));
            HwndScheduleRepaint(hwnd);
            return 0;
        }

        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;

        case WM_MOUSEMOVE: {
            int x = GET_X_LPARAM(lp);
            int y = GET_Y_LPARAM(lp);
            int idx = ButtonFromPoint(tb, x, y);
            if (idx >= 0 && !tb->buttons[idx].enabled) {
                idx = -1;
            }
            if (idx != tb->hotIndex) {
                tb->hotIndex = idx;
                bool markup = idx >= 0 && MarkupTypeFromCmd(tb->buttons[idx].cmdId) != AnnotationType::Unknown;
                UpdateSelectionTip(tb, markup ? -1 : idx);
                HwndScheduleRepaint(hwnd);
            }
            AnnotationType type = AnnotationType::Unknown;
            if (idx >= 0) {
                type = MarkupTypeFromCmd(tb->buttons[idx].cmdId);
            }
            if (type != AnnotationType::Unknown) {
                if (tb->bubbleButton != idx || !tb->bubble || !IsWindowVisible(tb->bubble)) {
                    ShowColorBubble(tb, idx);
                } else if (tb->bubble) {
                    KillTimer(tb->bubble, kBubbleHideTimerId);
                }
            } else {
                ScheduleColorBubbleHide(tb);
            }
            TrackMouseLeave(tb);
            return 0;
        }

        case WM_MOUSELEAVE:
            tb->trackingMouse = false;
            if (tb->hotIndex != -1) {
                tb->hotIndex = -1;
                HwndScheduleRepaint(hwnd);
            }
            UpdateSelectionTip(tb, -1);
            ScheduleColorBubbleHide(tb);
            return 0;

        case WM_LBUTTONDOWN: {
            int idx = ButtonFromPoint(tb, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (idx >= 0 && tb->buttons[idx].enabled) {
                tb->pressedIndex = idx;
            } else {
                tb->pressedIndex = -1;
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            int idx = ButtonFromPoint(tb, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            int pressed = tb->pressedIndex;
            tb->pressedIndex = -1;
            if (idx >= 0 && idx == pressed && tb->buttons[idx].enabled) {
                // The button itself draws with the tool's last color. A color in
                // the bubble is what sets a one-shot color.
                gMarkupColorPending = false;
                int cmdId = tb->buttons[idx].cmdId;
                MainWindow* win = tb->win;
                HideSelectionToolbar(win);
                HwndPostCommand(win->hwndFrame, cmdId, 0);
            }
            return 0;
        }

        case WM_RBUTTONUP: {
            int idx = ButtonFromPoint(tb, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (idx >= 0 && tb->buttons[idx].enabled) {
                AnnotationType type = MarkupTypeFromCmd(tb->buttons[idx].cmdId);
                if (type != AnnotationType::Unknown) {
                    ClearAnnotDrawStyleColor(type);
                    if (tb->bubbleButton == idx && tb->bubble && IsWindowVisible(tb->bubble)) {
                        ShowColorBubble(tb, idx);
                    }
                }
            }
            return 0;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            // Hover changes repaint the background and all button labels. Draw
            // them off-screen so the intermediate cleared background is never
            // visible while moving the pointer between buttons.
            DoubleBuffer buffer(hwnd, ClientRect(hwnd));
            PaintToolbar(tb, buffer.GetDC());
            buffer.Flush(hdc, &ps.rcPaint);
            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

static void RegisterSelectionToolbarClass() {
    static bool registered = false;
    if (registered) {
        return;
    }
    WNDCLASSEX wcex{};
    FillWndClassEx(wcex, kSelectionToolbarClassName, WndProcSelectionToolbar);
    wcex.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassEx(&wcex);
    registered = true;
}

static bool GetSelectionBounds(MainWindow* win, Rect& out) {
    DisplayModel* dm = win->AsFixed();
    if (!dm) {
        return false;
    }
    WindowTab* tab = win->CurrentTab();
    if (!tab || !tab->selectionOnPage) {
        return false;
    }
    Rect canvas = win->canvasRc;
    Rect bounds;
    bool first = true;
    for (SelectionOnPage& sel : *tab->selectionOnPage) {
        Rect r = sel.GetRect(dm).Intersect(canvas);
        if (r.IsEmpty()) {
            continue;
        }
        if (first) {
            bounds = r;
            first = false;
        } else {
            bounds = bounds.Union(r);
        }
    }
    if (first) {
        return false;
    }
    out = bounds;
    return true;
}

static bool SelTbCanShowToolbar(MainWindow* win) {
    if (!win || !gGlobalPrefs->annotations.selectionToolbar || IsActivelySelecting(win)) {
        return false;
    }
    if (IsWordLookupVisible()) {
        return false;
    }
    DisplayModel* dm = win->AsFixed();
    if (!dm || dm->textSelection->result.len <= 0) {
        return false;
    }
    Rect sel;
    if (!GetSelectionBounds(win, sel)) {
        return false;
    }
    return true;
}

static void PositionToolbar(SelectionToolbar* tb, const Rect& sel) {
    MainWindow* win = tb->win;
    Rect canvas = win->canvasRc;
    int gap = SelPx(tb, 6);
    int w = tb->size.dx;
    int h = tb->size.dy;

    int x = sel.x + sel.dx / 2 - w / 2;
    int y = sel.y - gap - h;
    if (y < canvas.y) {
        y = sel.y + sel.dy + gap;
    }

    int maxX = canvas.x + canvas.dx - w;
    if (x > maxX) {
        x = maxX;
    }
    if (x < canvas.x) {
        x = canvas.x;
    }
    int maxY = canvas.y + canvas.dy - h;
    if (y > maxY) {
        y = maxY;
    }
    if (y < canvas.y) {
        y = canvas.y;
    }

    Rect clientPlaced(x, y, w, h);
    Rect placed = MapLtrClientRectToScreen(win->hwndCanvas, clientPlaced);
    Rect canvasScreen = MapLtrClientRectToScreen(win->hwndCanvas, canvas);
    int sx = placed.x;
    int sy = placed.y;
    int maxSx = canvasScreen.x + canvasScreen.dx - w;
    int maxSy = canvasScreen.y + canvasScreen.dy - h;
    if (sx < canvasScreen.x) {
        sx = canvasScreen.x;
    }
    if (sy < canvasScreen.y) {
        sy = canvasScreen.y;
    }
    if (sx > maxSx) {
        sx = maxSx;
    }
    if (sy > maxSy) {
        sy = maxSy;
    }
    Rect screenPlaced(sx, sy, w, h);
    if (screenPlaced == tb->lastPlaced) {
        return;
    }
    bool sizeChanged = screenPlaced.dx != tb->lastPlaced.dx || screenPlaced.dy != tb->lastPlaced.dy;
    tb->lastPlaced = screenPlaced;
    SetWindowPos(tb->hwnd, HWND_TOP, sx, sy, w, h, SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    // Moving preserves the toolbar's pixels. Reapplying the region on every
    // scroll forces a redraw and makes the popup flicker as it follows the page.
    if (sizeChanged) {
        UpdateFloatingPopupWindowRgn(tb->hwnd, SelPx(tb, kToolbarCornerRadius));
    }
    if (tb->bubble && IsWindowVisible(tb->bubble) && tb->bubbleButton >= 0) {
        ShowColorBubble(tb, tb->bubbleButton);
    }
}

static SelectionToolbar* GetOrCreateToolbar(MainWindow* win) {
    if (win->selectionToolbar) {
        return win->selectionToolbar;
    }
    RegisterSelectionToolbarClass();
    auto tb = new SelectionToolbar();
    tb->win = win;
    ApplyToolbarDpi(tb, DpiGet(win->hwndFrame));
    DWORD style = WS_POPUP;
    DWORD styleEx = WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    HWND hwnd = CreateWindowEx(styleEx, kSelectionToolbarClassName, nullptr, style, 0, 0, 0, 0, win->hwndFrame, nullptr,
                               GetModuleHandle(nullptr), tb);
    if (!hwnd) {
        delete tb;
        return nullptr;
    }
    win->selectionToolbar = tb;
    return tb;
}

void ShowSelectionToolbar(MainWindow* win) {
    if (!win || !gGlobalPrefs->annotations.selectionToolbar) {
        return;
    }
    if (IsWordLookupVisible()) {
        return;
    }
    DisplayModel* dm = win->AsFixed();
    if (!dm) {
        return;
    }
    if (dm->textSelection->result.len <= 0) {
        return;
    }
    Rect sel;
    if (!GetSelectionBounds(win, sel)) {
        return;
    }
    SelectionToolbar* tb = GetOrCreateToolbar(win);
    if (!tb) {
        return;
    }
    tb->tab = win->CurrentTab();
    tb->hotIndex = -1;
    tb->pressedIndex = -1;
    HideColorBubble(tb);
    InitButtons(tb, win);
    if (tb->nButtons == 0) {
        // every button was removed in the settings dialog
        HideSelectionToolbar(win);
        return;
    }
    ApplyToolbarDpi(tb, DpiGet(win->hwndFrame));
    LayoutToolbar(tb);
    PositionToolbar(tb, sel);
    ShowWindow(tb->hwnd, SW_SHOWNOACTIVATE);
    HwndScheduleRepaint(tb->hwnd);
}

void UpdateSelectionToolbarPosition(MainWindow* win) {
    if (!win) {
        return;
    }
    if (IsActivelySelecting(win)) {
        SelectionToolbar* activeTb = win->selectionToolbar;
        if (activeTb && activeTb->hwnd && IsWindowVisible(activeTb->hwnd)) {
            HideSelectionToolbar(win);
        }
        return;
    }
    SelectionToolbar* tb = win->selectionToolbar;
    if (!tb || !tb->hwnd || !IsWindowVisible(tb->hwnd)) {
        if (win->showSelection && SelTbCanShowToolbar(win)) {
            ShowSelectionToolbar(win);
        }
        return;
    }
    if (win->CurrentTab() != tb->tab) {
        HideSelectionToolbar(win);
        return;
    }
    Rect sel;
    if (!GetSelectionBounds(win, sel)) {
        HideSelectionToolbar(win);
        return;
    }
    // Follow every canvas frame, including small scroll steps and the final
    // frame. PositionToolbar skips unchanged screen rectangles, so stationary
    // selection/read-aloud repaints do not move or redraw the popup.
    int dpi = DpiGet(win->hwndFrame);
    if (tb->dpi != dpi) {
        ApplyToolbarDpi(tb, dpi);
        LayoutToolbar(tb);
    }
    PositionToolbar(tb, sel);
}

void RefreshSelectionToolbarTheme() {
    for (MainWindow* win : gWindows) {
        SelectionToolbar* tb = win ? win->selectionToolbar : nullptr;
        if (!tb || !tb->hwnd || !IsWindowVisible(tb->hwnd)) {
            continue;
        }
        if (tb->tip) {
            ThemeTooltip(tb->tip);
        }
        RedrawWindow(tb->hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
        if (tb->bubble && IsWindowVisible(tb->bubble)) {
            PresentColorBubble(tb);
        }
    }
}

void HideSelectionToolbar(MainWindow* win) {
    SelectionToolbar* tb = win ? win->selectionToolbar : nullptr;
    if (!tb || !tb->hwnd) {
        return;
    }
    if (IsWindowVisible(tb->hwnd)) {
        ShowWindow(tb->hwnd, SW_HIDE);
    }
    HideColorBubble(tb);
    tb->hotIndex = -1;
    tb->pressedIndex = -1;
    tb->tab = nullptr;
    tb->lastPlaced = Rect();
    if (tb->tip) {
        SendMessageW(tb->tip, TTM_POP, 0, 0);
    }
}

void DeleteSelectionToolbar(MainWindow* win) {
    SelectionToolbar* tb = win ? win->selectionToolbar : nullptr;
    if (!tb) {
        return;
    }
    if (tb->bubble) {
        HWND bubble = tb->bubble;
        tb->bubble = nullptr;
        DestroyWindow(bubble);
    }
    if (tb->hwnd) {
        DestroyWindow(tb->hwnd);
    }
    if (tb->fontOwned && tb->font) {
        DeleteObject(tb->font);
    }
    delete tb;
    win->selectionToolbar = nullptr;
}
