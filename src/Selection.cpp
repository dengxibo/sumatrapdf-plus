/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include <UIAutomationCore.h>
#include <UIAutomationCoreApi.h>
#include "utils/ScopedWin.h"
#include "utils/Dpi.h"
#include "utils/WinUtil.h"

#include "utils/Log.h"

#include "wingui/UIModels.h"

#include "Settings.h"
#include "DocController.h"
#include "EngineBase.h"
#include "EngineAll.h"
#include "GlobalPrefs.h"
#include "ChmModel.h"
#include "DisplayModel.h"
#include "TextSelection.h"
#include "ProgressUpdateUI.h"
#include "TextSearch.h"
#include "Notifications.h"
#include "SumatraConfig.h"
#include "SumatraPDF.h"
#include "MainWindow.h"
#include "HomePage.h"
#include "WindowTab.h"
#include "Selection.h"
#include "SelectionToolbar.h"
#include "Annotation.h"
#include "EbookAnnotations.h"
#include "Theme.h"
#include "PdfDarkMode.h"
#include "Toolbar.h"
#include "Translations.h"
#include "uia/Provider.h"
#include "Canvas.h"

static bool HighlightSameTextLine(const RectF& a, const RectF& b) {
    float lineH = std::max(a.dy, b.dy);
    if (lineH < 1.0f) {
        lineH = 1.0f;
    }
    float centerA = a.y + a.dy * 0.5f;
    float centerB = b.y + b.dy * 0.5f;
    return std::abs(centerA - centerB) < lineH * 0.45f;
}

float HighlightBandRatio(EngineBase* engine, int pageNo) {
    bool ocr = EngineMupdfPageUsesOcrText(engine, pageNo);
    float defaultRatio = ocr ? kOcrSelectionHighlightBandRatio : kSelectionHighlightBandRatio;
    float ratio = defaultRatio;
    if (gGlobalPrefs) {
        ratio =
            ocr ? gGlobalPrefs->fixedPageUI.ocrSelectionHeightRatio : gGlobalPrefs->fixedPageUI.selectionHeightRatio;
    }
    if (!(ratio >= 0.5f && ratio <= 1.5f)) {
        return defaultRatio;
    }
    return ratio;
}

RectF ScaleHighlightBandRect(RectF r, float bandRatio) {
    if (r.IsEmpty() || bandRatio <= 0) {
        return r;
    }

    float scale = bandRatio / kHighlightBandBaseRatio;
    float centerY = r.y + r.dy * (0.5f + kHighlightBandCenterOffsetRatio);
    float newDy = r.dy * scale;
    if (newDy < 1.0f) {
        newDy = 1.0f;
    }
    r.y = centerY - newDy * 0.5f;
    r.dy = newDy;
    return r;
}

RectF ExpandOcrXHeightBand(RectF r, int weight) {
    if (r.IsEmpty() || r.dy <= 1.f || r.dx <= 1.f || weight <= 0) {
        return r;
    }
    float avgW = r.dx / (float)weight;
    if (avgW < 1.f || r.dy >= avgW * 1.45f) {
        return r;
    }
    float up = r.dy * 0.65f;
    float down = r.dy * 0.42f;
    r.y -= up;
    r.dy += up + down;
    return r;
}

RectF MergeHighlightLineRect(RectF a, RectF b) {
    if (a.IsEmpty()) {
        return b;
    }
    if (b.IsEmpty()) {
        return a;
    }

    float x0 = std::min(a.x, b.x);
    float x1 = std::max(a.x + a.dx, b.x + b.dx);
    float bandDy = std::max(a.dy, b.dy);
    float centerY = (a.y + a.dy * 0.5f + b.y + b.dy * 0.5f) * 0.5f;
    return RectF(x0, centerY - bandDy * 0.5f, x1 - x0, bandDy);
}

bool GlyphJumpsToNextBandLine(const Rect& band, const Rect& c) {
    if (band.dy <= 0 || c.dy <= 0) {
        return false;
    }
    int yOverlap = std::min(band.y + band.dy, c.y + c.dy) - std::max(band.y, c.y);
    int minDy = std::min(band.dy, c.dy);
    return yOverlap * 10 < minDy * 3;
}

Rect BuildHighlightLineRect(Rect* c0, Rect* cEnd) {
    int x0 = INT_MAX;
    int x1 = INT_MIN;
    int y0 = INT_MAX;
    int y1 = INT_MIN;
    int n = 0;

    for (Rect* c = c0; c < cEnd; c++) {
        if (!c->x && !c->dx) {
            continue;
        }
        x0 = std::min(x0, c->x);
        x1 = std::max(x1, c->BR().x);
        y0 = std::min(y0, c->y);
        y1 = std::max(y1, c->y + c->dy);
        n++;
    }

    if (n == 0) {
        return Rect();
    }

    return Rect(x0, y0, x1 - x0, y1 - y0);
}

void NormalizeHighlightLineHeights(Vec<RectF>& rects) {
    for (size_t i = 0; i < rects.size(); i++) {
        if (rects[i].IsEmpty()) {
            continue;
        }

        float targetDy = rects[i].dy;
        for (size_t j = 0; j < rects.size(); j++) {
            if (j == i || rects[j].IsEmpty()) {
                continue;
            }
            if (HighlightSameTextLine(rects[i], rects[j])) {
                targetDy = std::min(targetDy, rects[j].dy);
            }
        }

        for (size_t j = 0; j < rects.size(); j++) {
            if (rects[j].IsEmpty()) {
                continue;
            }
            if (!HighlightSameTextLine(rects[i], rects[j])) {
                continue;
            }
            float center = rects[j].y + rects[j].dy * 0.5f;
            rects[j].dy = targetDy;
            rects[j].y = center - targetDy * 0.5f;
        }
    }
}

void NormalizeHighlightUniformHeight(Vec<RectF>& rects) {
    NormalizeNearbyHighlightHeights(rects);
}

void NormalizeNearbyHighlightHeights(Vec<RectF>& rects) {
    for (size_t i = 0; i + 1 < rects.size(); i++) {
        RectF& a = rects[i];
        RectF& b = rects[i + 1];
        if (a.IsEmpty() || b.IsEmpty()) {
            continue;
        }

        float lo = std::min(a.dy, b.dy);
        float hi = std::max(a.dy, b.dy);
        if (lo < 1.0f || hi < 1.0f) {
            continue;
        }
        // Only pair lines with similar font size (e.g. English title + Chinese subtitle).
        if (lo / hi < 0.55f) {
            continue;
        }

        float target = (a.dy + b.dy) * 0.5f;
        float centerA = a.y + a.dy * 0.5f;
        float centerB = b.y + b.dy * 0.5f;
        a.dy = target;
        a.y = centerA - target * 0.5f;
        b.dy = target;
        b.y = centerB - target * 0.5f;
    }
}

void PreparePdfHighlightRects(Vec<RectF>& rects, EngineBase* engine, int pageNo, bool vertical) {
    // A vertical selection is a column, not a horizontal text band. Extending
    // its height by a font-size ratio can run past the entire page.
    if (vertical) return;
    NormalizeNearbyHighlightHeights(rects);
    float ratio = HighlightBandRatio(engine, pageNo);
    for (RectF& rect : rects) {
        rect = ScaleHighlightBandRect(rect, ratio);
    }
}

void PreparePdfNativeLineRects(Vec<RectF>& rects, AnnotationType type, EngineBase* engine, int pageNo) {
    if (type != AnnotationType::Underline && type != AnnotationType::Squiggly && type != AnnotationType::StrikeOut)
        return;
    for (RectF& rect : rects) {
        if (rect.IsEmpty()) continue;
        float baseline, size, strikeY;
        if (!EngineMupdfGetTextLineMetrics(engine, pageNo, rect, &baseline, &size, &strikeY)) continue;
        // MuPDF derives stroke width and wave dimensions from quad height.
        // Use a font-size band, not glyph ink: bullets and punctuation have
        // much smaller outlines than neighboring text at the same size.
        float h = size * .8f;
        rect.dy = h;
        if (type == AnnotationType::StrikeOut) {
            // Cross the lowercase body rather than the ascender/descender box.
            rect.y = strikeY - h * 4.f / 7.f;
        } else if (type == AnnotationType::Underline || type == AnnotationType::Squiggly) {
            // Anchor to the baseline, so descenders elsewhere in the line do
            // not push the underline (or the entire wave) toward the next row.
            float top = baseline + size * .06f;
            rect.y = top + h / 32.f - h * 6.f / 7.f;
            // The wave spans h/7 below its crest. Align the straight
            // underline with its center rather than its upper crest.
            if (type == AnnotationType::Underline) rect.y += h / 14.f;
        }
    }
}

void PreparePdfOcrUnderlineRects(Vec<RectF>& rects, EngineBase* engine, int pageNo, bool vertical, bool squiggly) {
    if (vertical) return;
    RectF clip;
    float maxHeight = 0;
    for (RectF r : rects) {
        if (r.IsEmpty() || r.dy > r.dx * 1.5f) continue;
        clip = clip.IsEmpty() ? r : clip.Union(r);
        maxHeight = std::max(maxHeight, r.dy);
    }
    if (clip.IsEmpty()) return;
    clip.Inflate(maxHeight * .5f, maxHeight * 1.5f);
    clip = clip.Intersect(engine->PageMediabox(pageNo));
    float zoom = std::min(3.f, sqrtf(4000000.f / (clip.dx * clip.dy)));
    RenderPageArgs args(pageNo, zoom, 0, &clip, RenderTarget::Export);
    RenderedBitmap* bitmap = engine->RenderPage(args);
    if (!bitmap) return;
    defer {
        delete bitmap;
    };
    // Scans often render as paletted DIBs, which GetBitmapPixels cannot read.
    // Normalize to a top-down RGB bitmap before inspecting the ink.
    Size size = bitmap->GetSize();
    HBITMAP rgb = CreateMemoryBitmap(size);
    if (!rgb) return;
    defer {
        DeleteObject(rgb);
    };
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return;
    HGDIOBJ old = SelectObject(dc, rgb);
    bool copied = bitmap->Blit(dc, Rect(0, 0, size.dx, size.dy));
    SelectObject(dc, old);
    DeleteDC(dc);
    if (!copied) return;
    BitmapPixels* pixels = GetBitmapPixels(rgb);
    if (!pixels) return;
    defer {
        FinalizeBitmapPixels(pixels);
    };
    Rect deviceClip = engine->Transform(clip, pageNo, zoom, 0).Round();
    for (RectF& rect : rects) {
        if (rect.IsEmpty() || rect.dy > rect.dx * 1.5f) continue;
        RectF band = engine->Transform(rect, pageNo, zoom, 0);
        // This probe is for horizontal OCR rows; rotated columns use their
        // writing direction when their annotation quad is generated instead.
        if (band.dy > band.dx * 1.5f) continue;
        int left = limitValue((int)ceilf(band.x) - deviceClip.x, 0, pixels->size.dx - 1);
        int right = limitValue((int)floorf(band.x + band.dx) - deviceClip.x, left + 1, pixels->size.dx);
        int top = limitValue((int)(band.y - band.dy * .4f) - deviceClip.y, 0, pixels->size.dy - 1);
        int bottom = limitValue((int)(band.y + band.dy * 2.f) - deviceClip.y, top + 1, pixels->size.dy);
        struct InkRun {
            int top;
            int bottom;
            int mass;
        };
        Vec<InkRun> runs;
        InkRun run{};
        int threshold = std::max(2, (right - left) / 40);
        for (int y = top; y <= bottom; y++) {
            int count = 0;
            if (y < bottom) {
                for (int x = left; x < right; x++) {
                    COLORREF c = GetPixel(pixels, x, y);
                    int lo = std::min((int)GetRValue(c), std::min((int)GetGValue(c), (int)GetBValue(c)));
                    int hi = std::max((int)GetRValue(c), std::max((int)GetGValue(c), (int)GetBValue(c)));
                    // Ignore colored marks already on the page.
                    if (hi < 180 && hi - lo < 50) count++;
                }
            }
            if (count >= threshold) {
                if (!run.mass) run.top = y;
                run.bottom = y + 1;
                run.mass += count;
            } else if (run.mass && (y - run.bottom >= 1 || y == bottom)) {
                if (run.bottom - run.top >= std::max(2, (int)(band.dy * .12f))) runs.Append(run);
                run = {};
            }
        }
        float center = band.y + band.dy * .5f - deviceClip.y;
        int best = -1;
        float distance = band.dy;
        for (int i = 0; i < runs.Size(); i++) {
            InkRun r = runs[i];
            float d = std::max((float)r.top - center, std::max(center - r.bottom, 0.f));
            if (d < distance) {
                distance = d;
                best = i;
            }
        }
        if (best < 0 || distance > band.dy * .35f) continue;
        // Sparse descenders can fall below the row-density threshold and form
        // a separate ink run. They still belong to this OCR text box, not to
        // the next line whose gap limits the annotation's wave size.
        float rowBottom = band.y + band.dy - deviceClip.y;
        while (best + 1 < runs.Size() && runs[best + 1].top < rowBottom &&
               runs[best + 1].top - runs[best].bottom < band.dy * .35f) {
            best++;
        }
        float inkBottom = (float)runs[best].bottom + deviceClip.y;
        float gap = std::max(1.f, band.dy * .035f);
        float height = band.dy;
        if (best + 1 < runs.Size()) {
            float nextTop = (float)runs[best + 1].top + deviceClip.y;
            float available = nextTop - inkBottom;
            gap = std::min(gap, available * .2f);
            float space = available - gap * 2;
            float extent = squiggly ? 1.f / 7.f + 1.f / 16.f : 1.f / 16.f;
            // Wave height also controls MuPDF's stroke width and wavelength.
            // Keep it tied to the text size instead of varying it per row.
            if (space > 0 && !squiggly) height = std::min(height, space / extent);
        }
        // MuPDF draws the underline (or the wave's upper crest) 1/7 of
        // the quad height above its bottom. Account for half the stroke too.
        band.y = inkBottom + gap + height / 32.f - height * 6.f / 7.f;
        band.dy = height;
        rect = engine->Transform(band, pageNo, zoom, 0, true);
    }
}

SelectionOnPage::SelectionOnPage(int pageNo, const RectF* const rect) {
    this->pageNo = pageNo;
    if (rect) {
        this->rect = *rect;
    } else {
        this->rect = RectF();
    }
}

Rect SelectionOnPage::GetRect(DisplayModel* dm) const {
    // if the page is not visible, we return an empty rectangle
    PageInfo* pageInfo = dm->GetPageInfo(pageNo);
    if (!pageInfo || pageInfo->visibleRatio <= 0.0) {
        return Rect();
    }

    return dm->CvtToScreen(pageNo, rect);
}

Vec<SelectionOnPage>* SelectionOnPage::FromRectangle(DisplayModel* dm, Rect rect) {
    Vec<SelectionOnPage>* sel = new Vec<SelectionOnPage>();

    for (int pageNo = dm->GetEngine()->PageCount(); pageNo >= 1; --pageNo) {
        PageInfo* pi = dm->GetPageInfo(pageNo);
        ReportIf(!(!pi || 0.0 == pi->visibleRatio || pi->isShown));
        if (!pi || !pi->isShown) {
            continue;
        }

        Rect intersect = rect.Intersect(pi->pageOnScreen);
        if (intersect.IsEmpty()) {
            continue;
        }

        /* selection intersects with a page <pageNo> on the screen */
        RectF isectD = dm->CvtFromScreen(intersect, pageNo);
        sel->Append(SelectionOnPage(pageNo, &isectD));
    }
    sel->Reverse();

    if (sel->size() == 0) {
        delete sel;
        return nullptr;
    }
    return sel;
}

Vec<SelectionOnPage>* SelectionOnPage::FromTextSelect(TextSel* textSel) {
    Vec<SelectionOnPage>* sel = new Vec<SelectionOnPage>(textSel->len);

    for (int i = textSel->len - 1; i >= 0; i--) {
        RectF rect = ToRectF(textSel->rects[i]);
        sel->Append(SelectionOnPage(textSel->pages[i], &rect));
    }
    sel->Reverse();

    if (sel->size() == 0) {
        delete sel;
        return nullptr;
    }
    return sel;
}

void ClearSelectionIfCurrent(MainWindow* win, Vec<SelectionOnPage>* sel) {
    if (!win || !sel || !IsMainWindowValid(win) || !win->IsDocLoaded()) {
        return;
    }
    WindowTab* tab = win->CurrentTab();
    if (!tab || tab->selectionOnPage != sel) {
        return;
    }
    DeleteOldSelectionInfo(win, true);
    ScheduleRepaint(win, 0);
}

void DeleteOldSelectionInfo(MainWindow* win, bool alsoTextSel) {
    HideSelectionToolbar(win);
    win->showSelection = false;
    win->selectionMeasure = SizeF();
    WindowTab* tab = win->CurrentTab();
    if (!tab) {
        return;
    }

    delete tab->selectionOnPage;
    tab->selectionOnPage = nullptr;
    if (alsoTextSel && tab->AsFixed()) {
        tab->AsFixed()->textSelection->Reset();
    }
}

void PaintTransparentRectangles(HDC hdc, Rect screenRc, Vec<Rect>& rects, COLORREF selectionColor, u8 alpha, int pad) {
    // create path from rectangles
    Gdiplus::GraphicsPath path(Gdiplus::FillModeWinding);
    screenRc.Inflate(pad, pad);
    for (size_t i = 0; i < rects.size(); i++) {
        Rect rc = rects.at(i);
        if (pad > 0) {
            rc.Inflate(pad, pad);
        }
        rc = rc.Intersect(screenRc);
        if (!rc.IsEmpty()) {
            path.AddRectangle(ToGdipRect(rc));
        }
    }

    Gdiplus::Graphics gs(hdc);
    u8 r, g, b;
    UnpackColor(selectionColor, r, g, b);
    Gdiplus::Color c(alpha, r, g, b);
    Gdiplus::SolidBrush tmpBrush(c);
    gs.FillPath(&tmpBrush, &path);
}

static bool FindMatchPageUsesLightText() {
    if (!ThemeUsesDarkChrome()) {
        return false;
    }
    return GetPdfDocumentColorMode() != PdfDocumentColorMode::Light;
}

static float PixelLuminance01(u8 r, u8 g, u8 b) {
    return ((int)r * 299 + (int)g * 587 + (int)b * 114) / 255000.0f;
}

static u8 LerpChannel(u8 a, u8 b, float t) {
    return (u8)(a + (b - a) * t + 0.5f);
}

static void PaintFindMatchMarkerRectangles(HDC hdc, Rect screenRc, Vec<Rect>& rects, COLORREF color, int opacity) {
    opacity = std::clamp(opacity, 0, 100);
    constexpr int kPadX = 2;
    constexpr int kPadY = 1;

    struct TightPaddedRect {
        Rect tight;
        Rect padded;
    };
    Vec<TightPaddedRect> work;
    Rect bounds;
    for (Rect rect : rects) {
        Rect tight = rect.Intersect(screenRc);
        if (tight.IsEmpty()) {
            continue;
        }
        Rect padded = tight;
        padded.Inflate(kPadX, kPadY);
        padded = padded.Intersect(screenRc);
        TightPaddedRect tpr{tight, padded};
        work.Append(tpr);
        bounds = bounds.IsEmpty() ? padded : bounds.Union(padded);
    }
    if (bounds.IsEmpty()) {
        return;
    }

    HBITMAP bitmap = CreateMemoryBitmap(bounds.Size());
    HDC bitmapDc = CreateCompatibleDC(hdc);
    if (!bitmap || !bitmapDc) {
        DeleteObject(bitmap);
        DeleteDC(bitmapDc);
        return;
    }
    HGDIOBJ prevBitmap = SelectObject(bitmapDc, bitmap);
    if (!BitBlt(bitmapDc, 0, 0, bounds.dx, bounds.dy, hdc, bounds.x, bounds.y, SRCCOPY)) {
        SelectObject(bitmapDc, prevBitmap);
        DeleteObject(bitmap);
        DeleteDC(bitmapDc);
        return;
    }

    DIBSECTION info{};
    int infoSize = GetObject(bitmap, sizeof(info), &info);
    if (infoSize < (int)sizeof(info.dsBm) || !info.dsBm.bmBits || info.dsBm.bmBitsPixel != 32) {
        SelectObject(bitmapDc, prevBitmap);
        DeleteObject(bitmap);
        DeleteDC(bitmapDc);
        return;
    }

    u8 hr, hg, hb;
    UnpackColor(color, hr, hg, hb);
    const u8 yellow[3] = {hb, hg, hr};
    const u8 black[3] = {0, 0, 0};
    const bool lightTextPage = FindMatchPageUsesLightText();
    const float blend = opacity / 100.0f;

    u8* pixels = (u8*)info.dsBm.bmBits;
    for (const TightPaddedRect& tpr : work) {
        int xStart = tpr.padded.x - bounds.x;
        int yStart = tpr.padded.y - bounds.y;
        for (int y = yStart; y < yStart + tpr.padded.dy; y++) {
            u8* row = pixels + y * info.dsBm.bmWidthBytes;
            for (int x = xStart; x < xStart + tpr.padded.dx; x++) {
                u8* pixel = row + x * 4;
                u8 origB = pixel[0];
                u8 origG = pixel[1];
                u8 origR = pixel[2];
                int sx = bounds.x + x;
                int sy = bounds.y + y;
                bool inTight = sx >= tpr.tight.x && sx < tpr.tight.x + tpr.tight.dx && sy >= tpr.tight.y &&
                               sy < tpr.tight.y + tpr.tight.dy;

                u8 markerB = yellow[0];
                u8 markerG = yellow[1];
                u8 markerR = yellow[2];
                if (inTight) {
                    // Use source luminance as ink coverage so anti-aliased glyph edges stay smooth.
                    float lum = PixelLuminance01(origR, origG, origB);
                    float ink = lightTextPage ? lum : (1.0f - lum);
                    ink = std::clamp(ink * 1.1f - 0.04f, 0.0f, 1.0f);
                    markerB = LerpChannel(yellow[0], black[0], ink);
                    markerG = LerpChannel(yellow[1], black[1], ink);
                    markerR = LerpChannel(yellow[2], black[2], ink);
                }

                pixel[0] = LerpChannel(origB, markerB, blend);
                pixel[1] = LerpChannel(origG, markerG, blend);
                pixel[2] = LerpChannel(origR, markerR, blend);
            }
        }
    }

    BitBlt(hdc, bounds.x, bounds.y, bounds.dx, bounds.dy, bitmapDc, 0, 0, SRCCOPY);
    SelectObject(bitmapDc, prevBitmap);
    DeleteObject(bitmap);
    DeleteDC(bitmapDc);
}

void PaintFindMatchHighlightRectangles(HDC hdc, Rect screenRc, Vec<Rect>& rects, COLORREF color, u8 alpha) {
    if (rects.empty()) {
        return;
    }
    u8 a = alpha > 0 ? alpha : kSelectionDefaultAlpha;
    if (ThemeUsesDarkChrome()) {
        // Match the search-results list: yellow marker band with dark text for contrast.
        int opacity = (int)a * 100 / 255;
        opacity = std::clamp(opacity, 80, 100);
        PaintFindMatchMarkerRectangles(hdc, screenRc, rects, color, opacity);
        return;
    }
    PaintTransparentRectangles(hdc, screenRc, rects, color, a);
}

static u8 MultiplyChannel(u8 backdrop, u8 highlight) {
    return (u8)(((unsigned)backdrop * highlight + 127) / 255);
}

void PaintHighlightRectangles(HDC hdc, Rect screenRc, Vec<Rect>& rects, COLORREF color, int opacity) {
    opacity = std::clamp(opacity, 0, 100);
    Rect bounds;
    Vec<Rect> clippedRects;
    for (Rect rect : rects) {
        Rect clipped = rect.Intersect(screenRc);
        if (clipped.IsEmpty()) {
            continue;
        }
        bounds = bounds.IsEmpty() ? clipped : bounds.Union(clipped);
        clippedRects.Append(rect);
    }
    if (bounds.IsEmpty()) {
        return;
    }

    HBITMAP bitmap = CreateMemoryBitmap(bounds.Size());
    HDC bitmapDc = CreateCompatibleDC(hdc);
    if (!bitmap || !bitmapDc) {
        DeleteObject(bitmap);
        DeleteDC(bitmapDc);
        return;
    }
    HGDIOBJ prevBitmap = SelectObject(bitmapDc, bitmap);
    if (!BitBlt(bitmapDc, 0, 0, bounds.dx, bounds.dy, hdc, bounds.x, bounds.y, SRCCOPY)) {
        SelectObject(bitmapDc, prevBitmap);
        DeleteObject(bitmap);
        DeleteDC(bitmapDc);
        return;
    }

    DIBSECTION info{};
    int infoSize = GetObject(bitmap, sizeof(info), &info);
    if (infoSize < (int)sizeof(info.dsBm) || !info.dsBm.bmBits || info.dsBm.bmBitsPixel != 32) {
        SelectObject(bitmapDc, prevBitmap);
        DeleteObject(bitmap);
        DeleteDC(bitmapDc);
        return;
    }

    u8 hr, hg, hb;
    UnpackColor(color, hr, hg, hb);
    const u8 highlight[3] = {hb, hg, hr};

    COLORREF pageBg;
    COLORREF pageText = ThemePageRenderColors(pageBg, true);
    u8 tr, tg, tb, br, bg, bb;
    UnpackColor(pageText, tr, tg, tb);
    UnpackColor(pageBg, br, bg, bb);
    float textLum = PixelLuminance01(tr, tg, tb);
    float paperLum = PixelLuminance01(br, bg, bb);
    bool lightText = textLum > paperLum;

    u8* pixels = (u8*)info.dsBm.bmBits;
    for (Rect originalRect : clippedRects) {
        Rect rect = originalRect.Intersect(screenRc);
        float radius = std::min(originalRect.dy * 0.1f, originalRect.dx * 0.5f);
        int xStart = rect.x - bounds.x;
        int yStart = rect.y - bounds.y;
        for (int y = yStart; y < yStart + rect.dy; y++) {
            u8* row = pixels + y * info.dsBm.bmWidthBytes;
            for (int x = xStart; x < xStart + rect.dx; x++) {
                u8* pixel = row + x * 4;
                float sx = bounds.x + x - originalRect.x + 0.5f;
                float sy = bounds.y + y - originalRect.y + 0.5f;
                float cornerX = radius - std::min(sx, originalRect.dx - sx);
                float cornerY = radius - std::min(sy, originalRect.dy - sy);
                float coverage = 1.f;
                if (cornerX > 0.f && cornerY > 0.f) {
                    coverage = std::clamp(radius + 0.5f - hypotf(cornerX, cornerY), 0.f, 1.f);
                }
                int pixelOpacity = (int)(opacity * coverage + 0.5f);
                if (lightText) {
                    // Multiply leaves black paper black and only colors the
                    // light glyphs. Recover continuous glyph coverage using
                    // the theme endpoints, then put dark ink on the marker.
                    float lum = PixelLuminance01(pixel[2], pixel[1], pixel[0]);
                    float ink = std::clamp((lum - paperLum) / (textLum - paperLum), 0.f, 1.f);
                    for (int k = 0; k < 3; k++) {
                        u8 marked = LerpChannel(highlight[k], 0, ink);
                        pixel[k] = LerpChannel(pixel[k], marked, pixelOpacity / 100.f);
                    }
                    continue;
                }
                u8 mul = MultiplyChannel(pixel[0], highlight[0]);
                pixel[0] = (u8)(pixel[0] + (mul - pixel[0]) * pixelOpacity / 100);
                mul = MultiplyChannel(pixel[1], highlight[1]);
                pixel[1] = (u8)(pixel[1] + (mul - pixel[1]) * pixelOpacity / 100);
                mul = MultiplyChannel(pixel[2], highlight[2]);
                pixel[2] = (u8)(pixel[2] + (mul - pixel[2]) * pixelOpacity / 100);
            }
        }
    }

    BitBlt(hdc, bounds.x, bounds.y, bounds.dx, bounds.dy, bitmapDc, 0, 0, SRCCOPY);
    SelectObject(bitmapDc, prevBitmap);
    DeleteObject(bitmap);
    DeleteDC(bitmapDc);
}

COLORREF GetSelectionHighlightColor() {
    ParsedColor* parsedCol = GetPrefsColor(gGlobalPrefs->fixedPageUI.selectionColor);
    return parsedCol->col;
}

COLORREF GetFindMatchHighlightColor() {
    ParsedColor* parsedCol = GetPrefsColor(gGlobalPrefs->fixedPageUI.findMatchColor);
    return parsedCol->col;
}

void PaintSelection(MainWindow* win, HDC hdc) {
    ReportIf(!win->AsFixed());

    Vec<Rect> rects;

    if (win->mouseAction == MouseAction::Selecting) {
        // during rectangle selection
        Rect selRect = win->selectionRect;
        if (selRect.dx < 0) {
            selRect.x += selRect.dx;
            selRect.dx *= -1;
        }
        if (selRect.dy < 0) {
            selRect.y += selRect.dy;
            selRect.dy *= -1;
        }

        rects.Append(selRect);
    } else {
        // during text selection or after selection is done
        if (MouseAction::SelectingText == win->mouseAction) {
            // double/triple-click set the glyph range immediately; only extend
            // on repaint when the pointer has actually moved (issue #5712).
            int endX = win->selectionRect.x + win->selectionRect.dx;
            int endY = win->selectionRect.y + win->selectionRect.dy;
            bool dragged = IsDragDistance(win->selectionRect.x, endX, win->selectionRect.y, endY);
            UpdateTextSelection(win, dragged);
            if (!win->CurrentTab()->selectionOnPage) {
                // prevent the selection from disappearing while the
                // user is still at it (OnSelectionStop removes it
                // if it is still empty at the end)
                win->CurrentTab()->selectionOnPage = new Vec<SelectionOnPage>();
                win->showSelection = true;
            }
        }

        ReportDebugIf(!win->CurrentTab()->selectionOnPage);
        if (!win->CurrentTab()->selectionOnPage) {
            return;
        }

        DisplayModel* dm = win->AsFixed();
        bool tightenRects = dm->textSelection->result.len > 0;
        if (tightenRects) {
            int pageCount = dm->GetEngine()->PageCount();
            for (int pageNo = 1; pageNo <= pageCount; pageNo++) {
                Vec<RectF> pageRects;
                for (SelectionOnPage& sel : *win->CurrentTab()->selectionOnPage) {
                    if (sel.pageNo != pageNo) {
                        continue;
                    }
                    PageInfo* pageInfo = dm->GetPageInfo(sel.pageNo);
                    if (!pageInfo || pageInfo->visibleRatio <= 0.0) {
                        continue;
                    }
                    pageRects.Append(sel.rect);
                }
                if (pageRects.Size() == 0) {
                    continue;
                }
                bool verticalPdf = str::EqI(dm->GetEngine()->defaultExt, ".pdf") &&
                                   PageHasVerticalGlyphLayout(dm->GetEngine(), pageNo);
                PreparePdfHighlightRects(pageRects, dm->GetEngine(), pageNo, verticalPdf);
                for (RectF& rf : pageRects) {
                    Rect sr = dm->CvtToScreen(pageNo, rf);
                    if (!sr.IsEmpty()) {
                        rects.Append(sr);
                    }
                }
            }
        } else {
            for (SelectionOnPage& sel : *win->CurrentTab()->selectionOnPage) {
                rects.Append(sel.GetRect(dm));
            }
        }
    }

    ParsedColor* parsedCol = GetPrefsColor(gGlobalPrefs->fixedPageUI.selectionColor);
    u8 alpha = GetAlpha(parsedCol->col);
    if (alpha == 0) {
        alpha = kSelectionDefaultAlpha;
    }
    PaintTransparentRectangles(hdc, win->canvasRc, rects, parsedCol->col, alpha, 2);
}

static constexpr int kMaxReselectTextChars = 2000;
static constexpr int kReselectPageRadius = 3;

static bool ReselectTextAfterLayoutChange(DisplayModel* dm, TextSelection* ts, int nearPage, const WCHAR* text) {
    EngineBase* engine = dm->GetEngine();
    if (!engine || str::IsEmpty(text)) {
        return false;
    }
    if (!dm->ValidPageNo(nearPage)) {
        nearPage = dm->FirstVisiblePageNo();
    }
    if (!dm->ValidPageNo(nearPage)) {
        nearPage = 1;
    }

    int pageCount = dm->PageCount();
    for (int delta = 0; delta <= kReselectPageRadius; delta++) {
        int candidates[2] = {nearPage + delta, nearPage - delta};
        int n = delta == 0 ? 1 : 2;
        for (int i = 0; i < n; i++) {
            int pageNo = candidates[i];
            if (!dm->ValidPageNo(pageNo) || pageNo > pageCount) {
                continue;
            }
            TextSearch search(engine);
            TextSel* sel = search.FindFirst(pageNo, text);
            if (sel && sel->len > 0) {
                ts->Reset();
                ts->CopySelection(&search);
                return true;
            }
        }
    }
    return false;
}

void RefreshTextSelectionAfterLayoutChange(WindowTab* tab, MainWindow* win) {
    if (!tab) {
        return;
    }
    DisplayModel* dm = tab->AsFixed();
    if (!dm) {
        return;
    }
    TextSelection* ts = dm->textSelection;
    if (!ts || ts->startPage < 0 || ts->startGlyph < 0 || ts->result.len == 0) {
        return;
    }

    int nearPage = ts->startPage;
    WCHAR* savedText = ts->ExtractText(" ");
    if (str::IsEmpty(savedText)) {
        str::Free(savedText);
        if (win && win->CurrentTab() == tab) {
            DeleteOldSelectionInfo(win, true);
        }
        return;
    }
    str::NormalizeWSInPlace(savedText);
    if (str::Len(savedText) > kMaxReselectTextChars) {
        str::Free(savedText);
        if (win && win->CurrentTab() == tab) {
            DeleteOldSelectionInfo(win, true);
        }
        return;
    }

    EbookAnnotationsInvalidateLayoutCaches(tab);

    ts->Reset();

    bool ok = ReselectTextAfterLayoutChange(dm, ts, nearPage, savedText);
    str::Free(savedText);
    if (!ok) {
        if (win && win->CurrentTab() == tab) {
            DeleteOldSelectionInfo(win, true);
        }
        return;
    }

    delete tab->selectionOnPage;
    tab->selectionOnPage = SelectionOnPage::FromTextSelect(&ts->result);
    if (!tab->selectionOnPage) {
        if (win && win->CurrentTab() == tab) {
            DeleteOldSelectionInfo(win, true);
        }
        return;
    }

    if (win && win->CurrentTab() == tab) {
        win->showSelection = true;
        UpdateSelectionToolbarPosition(win);
        if (win->uiaProvider) {
            win->uiaProvider->OnSelectionChanged();
        }
        ScheduleRepaint(win, 0);
    }
}

void UpdateTextSelection(MainWindow* win, bool select) {
    if (!win->AsFixed()) {
        return;
    }

    // logf("UpdateTextSelection: select: %d\n", (int)select);
    DisplayModel* dm = win->AsFixed();
    if (select) {
        int pageNo = dm->GetPageNoByPoint(win->selectionRect.BR());
        if (win->ctrl->ValidPageNo(pageNo)) {
            PointF pt = dm->CvtFromScreen(win->selectionRect.BR(), pageNo);
            dm->textSelection->SelectUpTo(pageNo, pt.x, pt.y);
        }
    }

    DeleteOldSelectionInfo(win);
    win->CurrentTab()->selectionOnPage = SelectionOnPage::FromTextSelect(&dm->textSelection->result);
    win->showSelection = win->CurrentTab()->selectionOnPage != nullptr;

    if (win->uiaProvider) {
        win->uiaProvider->OnSelectionChanged();
    }
}

// isTextSelectionOut is set to true if this is text-only selection (as opposed to
// rectangular selection)
// caller needs to str::Free() the result
TempStr GetSelectedTextTemp(WindowTab* tab, const char* lineSep, bool& isTextOnlySelectionOut, bool mergeLines) {
    if (!tab || !tab->selectionOnPage) {
        return nullptr;
    }
    if (tab->selectionOnPage->size() == 0) {
        return nullptr;
    }
    DisplayModel* dm = tab->AsFixed();
    ReportIf(!dm);
    if (!dm) {
        return nullptr;
    }
    if (dm->GetEngine()->IsImageCollection()) {
        return nullptr;
    }

    isTextOnlySelectionOut = dm->textSelection->result.len > 0;
    if (isTextOnlySelectionOut) {
        WCHAR* s = dm->textSelection->ExtractText(lineSep, mergeLines);
        TempStr res = ToUtf8Temp(s);
        str::Free(s);
        return res;
    }
    StrVec selections;
    for (SelectionOnPage& sel : *tab->selectionOnPage) {
        // selection may reference pages that no longer exist after a reload
        if (!dm->ValidPageNo(sel.pageNo)) {
            continue;
        }
        char* text = dm->GetTextInRegion(sel.pageNo, sel.rect, mergeLines);
        if (!str::IsEmpty(text)) {
            selections.Append(text);
        }
        str::Free(text);
    }
    if (selections.Size() == 0) {
        return nullptr;
    }
    TempStr s = JoinTemp(&selections, lineSep);
    return s;
}

static bool IsEastAsianCopyChar(int cp) {
    return (cp >= 0x2e80 && cp <= 0x9fff) || (cp >= 0xac00 && cp <= 0xd7af) || (cp >= 0xf900 && cp <= 0xfaff) ||
           (cp >= 0xff01 && cp <= 0xff60) || (cp >= 0x20000 && cp <= 0x323af);
}

static TempStr CopyTextAsSingleParagraph(const char* text) {
    int len = (int)str::Len(text);
    StrBuilder result;
    int lineStart = 0;
    int previous = 0;
    for (int i = 0; i <= len;) {
        if (i < len && text[i] != '\r' && text[i] != '\n') {
            ++i;
            continue;
        }
        int start = lineStart;
        int end = i;
        if (lineStart > 0) {
            while (start < end && (text[start] == ' ' || text[start] == '\t')) ++start;
        }
        if (i < len) {
            while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\t')) --end;
        }
        if (start < end) {
            int first = start;
            int next = Utf8CodepointNext(text, end, first);
            if (previous && !(IsEastAsianCopyChar(previous) && IsEastAsianCopyChar(next))) {
                result.AppendChar(' ');
            }
            result.Append(text + start, end - start);
            int last = end - 1;
            while (last > start && ((u8)text[last] & 0xc0) == 0x80) --last;
            previous = Utf8CodepointNext(text, end, last);
        }
        lineStart = ++i;
    }
    return str::DupTemp(result.LendData());
}

void CopySelectionToClipboard(MainWindow* win, bool singleParagraph) {
    WindowTab* tab = win->CurrentTab();
    ReportIf(tab->selectionOnPage->size() == 0 && win->mouseAction != MouseAction::SelectingText);

    if (!OpenClipboard(nullptr)) {
        return;
    }
    EmptyClipboard();
    defer {
        CloseClipboard();
    };

    DisplayModel* dm = win->AsFixed();
    TempStr selText = nullptr;
    bool isTextOnlySelectionOut = false;
    if (!gDisableDocumentRestrictions && (dm && !dm->GetEngine()->AllowsCopyingText())) {
        NotificationCreateArgs args;
        args.hwndParent = win->hwndCanvas;
        args.msg = _TRA("Copying text was denied (copying as image only)");
        ShowNotification(args);
    } else {
        selText = GetSelectedTextTemp(tab, "\r\n", isTextOnlySelectionOut, gGlobalPrefs->ocrCopyMerged);
    }

    if (singleParagraph && !str::IsEmpty(selText)) {
        selText = CopyTextAsSingleParagraph(selText);
    }
    if (!str::IsEmpty(selText)) {
        AppendTextToClipboard(selText);
    }

    if (isTextOnlySelectionOut) {
        // don't also copy the first line of a text selection as an image
        return;
    }

    if (!dm || !tab->selectionOnPage || tab->selectionOnPage->size() == 0) {
        return;
    }
    /* also copy a screenshot of the current selection to the clipboard */
    SelectionOnPage* selOnPage = &tab->selectionOnPage->at(0);
    if (!dm->ValidPageNo(selOnPage->pageNo)) {
        return;
    }
    float zoom = dm->GetZoomReal(selOnPage->pageNo);
    int rotation = dm->GetRotation();
    RenderPageArgs args(selOnPage->pageNo, zoom, rotation, &selOnPage->rect, RenderTarget::Export);
    RenderedBitmap* bmp = dm->GetEngine()->RenderPage(args);
    if (bmp) {
        CopyImageToClipboard(bmp->GetBitmap(), true);
    }
    delete bmp;
}

void OnSelectAll(MainWindow* win, bool textOnly) {
    if (win && win->IsCurrentTabAbout()) {
        if (HwndIsFocused(win->hwndHomeSearch)) {
            Edit_SetSel(win->hwndHomeSearch, 0, -1);
            return;
        }
        HomePageSelectAllFiles(win);
        return;
    }

    if (!HasPermission(Perm::CopySelection)) {
        return;
    }

    if (HwndIsFocused(win->hwndFindEdit) || HwndIsFocused(win->hwndPageEdit)) {
        EditSelectAll(GetFocus());
        return;
    }

    if (win->AsChm()) {
        win->AsChm()->SelectAll();
        return;
    }
    if (!win->AsFixed()) {
        return;
    }

    DisplayModel* dm = win->AsFixed();
    if (textOnly) {
        int pageNo;
        for (pageNo = 1; !dm->PageShown(pageNo); pageNo++) {
            ;
        }
        dm->textSelection->StartAt(pageNo, 0);
        for (pageNo = win->ctrl->PageCount(); !dm->PageShown(pageNo); pageNo--) {
            ;
        }
        dm->textSelection->SelectUpTo(pageNo, -1);
        win->selectionRect = Rect::FromXY(INT_MIN / 2, INT_MIN / 2, INT_MAX, INT_MAX);
        UpdateTextSelection(win);
    } else {
        DeleteOldSelectionInfo(win, true);
        win->selectionRect = Rect::FromXY(INT_MIN / 2, INT_MIN / 2, INT_MAX, INT_MAX);
        win->CurrentTab()->selectionOnPage = SelectionOnPage::FromRectangle(dm, win->selectionRect);
    }

    win->showSelection = win->CurrentTab()->selectionOnPage != nullptr;
    ScheduleRepaint(win, 0);
}

#define SELECT_AUTOSCROLL_AREA_WIDTH DpiScale(win->hwndFrame, 15)
#define SELECT_AUTOSCROLL_STEP_LENGTH DpiScale(win->hwndFrame, 10)

bool NeedsSelectionEdgeAutoscroll(MainWindow* win, int x, int y) {
    return x < SELECT_AUTOSCROLL_AREA_WIDTH || x > win->canvasRc.dx - SELECT_AUTOSCROLL_AREA_WIDTH ||
           y < SELECT_AUTOSCROLL_AREA_WIDTH || y > win->canvasRc.dy - SELECT_AUTOSCROLL_AREA_WIDTH;
}

void OnSelectionEdgeAutoscroll(MainWindow* win, int x, int y) {
    int dx = 0, dy = 0;

    if (x < SELECT_AUTOSCROLL_AREA_WIDTH) {
        dx = -SELECT_AUTOSCROLL_STEP_LENGTH;
    } else if (x > win->canvasRc.dx - SELECT_AUTOSCROLL_AREA_WIDTH) {
        dx = SELECT_AUTOSCROLL_STEP_LENGTH;
    }
    if (y < SELECT_AUTOSCROLL_AREA_WIDTH) {
        dy = -SELECT_AUTOSCROLL_STEP_LENGTH;
    } else if (y > win->canvasRc.dy - SELECT_AUTOSCROLL_AREA_WIDTH) {
        dy = SELECT_AUTOSCROLL_STEP_LENGTH;
    }

    ReportIf(NeedsSelectionEdgeAutoscroll(win, x, y) != (dx != 0 || dy != 0));
    if (dx != 0 || dy != 0) {
        ReportIf(!win->AsFixed());
        DisplayModel* dm = win->AsFixed();
        Point oldOffset = dm->GetViewPort().TL();
        win->MoveDocBy(dx, dy);

        dx = dm->GetViewPort().x - oldOffset.x;
        dy = dm->GetViewPort().y - oldOffset.y;
        win->selectionRect.x -= dx;
        win->selectionRect.y -= dy;
        win->selectionRect.dx += dx;
        win->selectionRect.dy += dy;
    }
}

void OnSelectionStart(MainWindow* win, int x, int y, WPARAM) {
    ReportIf(!win->AsFixed());
    DeleteOldSelectionInfo(win, true);

    win->selectionRect = Rect(x, y, 0, 0);
    win->showSelection = true;
    win->mouseAction = MouseAction::Selecting;

    bool isShift = IsShiftPressed();
    bool isCtrl = IsCtrlPressed();

    // Ctrl+drag forces a rectangular selection
    if (!isCtrl || isShift) {
        DisplayModel* dm = win->AsFixed();
        int pageNo = dm->GetPageNoByPoint(Point(x, y));
        if (dm->ValidPageNo(pageNo)) {
            PointF pt = dm->CvtFromScreen(Point(x, y), pageNo);
            dm->textSelection->StartAt(pageNo, pt.x, pt.y);
            win->mouseAction = MouseAction::SelectingText;
        }
    }

    SetCapture(win->hwndCanvas);
    SetTimer(win->hwndCanvas, SMOOTHSCROLL_TIMER_ID, SMOOTHSCROLL_DELAY_IN_MS, nullptr);
    ScheduleRepaint(win, 0);
}

void OnSelectionStop(MainWindow* win, int x, int y, bool aborted) {
    if (GetCapture() == win->hwndCanvas) {
        ReleaseCapture();
    }
    KillTimer(win->hwndCanvas, SMOOTHSCROLL_TIMER_ID);

    // update the text selection before changing the selectionRect
    if (MouseAction::SelectingText == win->mouseAction) {
        bool dragged = IsDragDistance(win->selectionRect.x, x, win->selectionRect.y, y);
        UpdateTextSelection(win, dragged);
    }

    win->selectionRect = Rect::FromXY(win->selectionRect.x, win->selectionRect.y, x, y);
    if (aborted || (MouseAction::Selecting == win->mouseAction ? win->selectionRect.IsEmpty()
                                                               : !win->CurrentTab()->selectionOnPage)) {
        DeleteOldSelectionInfo(win, true);
    } else if (win->mouseAction == MouseAction::Selecting) {
        win->CurrentTab()->selectionOnPage = SelectionOnPage::FromRectangle(win->AsFixed(), win->selectionRect);
        win->showSelection = win->CurrentTab()->selectionOnPage != nullptr;
    }
    ScheduleRepaint(win, 0);

    if (win->ctrl && win->ctrl->PageCount() > 0) {
        int pageNo = win->ctrl->CurrentPageNo();
        if (win->ctrl->ValidPageNo(pageNo)) {
            UpdateToolbarCurrentPageText(win, pageNo);
            UpdateToolbarPageText(win, win->ctrl->PageCount(), win->ctrl->HasPageLabels());
        }
    }
    ToolbarUpdateStateForWindow(win, false);

    // ShowSelectionToolbar is called from Canvas after mouseAction is cleared.
}
