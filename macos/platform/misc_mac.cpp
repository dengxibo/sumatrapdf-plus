#include "utils/BaseUtil.h"
#include "utils/WinUtil.h"
#include "utils/FileUtil.h"
#include "utils/Log.h"
#include "wingui/UIModels.h"
#include "DocController.h"
#include "ProgressUpdateUI.h"
#include "EngineBase.h"
#include "EngineAll.h"
#include "Annotation.h"
#include "utils/TgaReader.h"
#include "utils/WebpReader.h"

#include "Settings.h"
#include "GlobalPrefs.h"
#include "AppTools.h"
#include "DisplayFilter.h"
#include "WordToc.h"
#include "PdfTocEditModel.h"
#include "LookupAudio.h"
#include "OcrService.h"
#include "FileThumbnails.h"
#include "OverlayScrollbar.h"
#include "StressTesting.h"
#include "SumatraPDF.h"
#include "EditAnnotations.h"
#include "Theme.h"

#include "gdi_mac.h"
#include "settings_mac.h"

EBookUI* GetEBookUI() {
    return gGlobalPrefs ? &gGlobalPrefs->eBookUI : nullptr;
}

TempStr GetNotImportantDataDirTemp() {
    TempStr dir = GetPathInAppDataDirTemp("SumatraPDF-data");
    dir::CreateAll(dir);
    return dir;
}

TempStr GetThumbnailCacheDirTemp() {
    TempStr dir = GetPathInAppDataDirTemp("SumatraPDF-thumbnails");
    dir::CreateAll(dir);
    return dir;
}

char* GetThumbnailPathTemp(const char* filePath) {
    if (!filePath) {
        return str::Dup("");
    }
    TempStr dir = GetThumbnailCacheDirTemp();
    TempStr base = path::GetBaseNameTemp(filePath);
    return str::Format("%s/%s.png", dir, base);
}

bool IsStressTesting() {
    return false;
}

bool ScrollbarsAreHidden() {
    return false;
}

void MaybeRedrawHomePage() {
}

void ContinueAnnotationResizeRender(DisplayModel*, int) {
}

bool AnnotationsAreDisabled() {
    return false;
}

bool ThemeCustomPaperKeepsArtwork() {
    return false;
}

bool ThemeRecolorKeepsChromatic() {
    return false;
}

bool ThemeUsesBlackChrome() {
    return false;
}

bool IsCurrentThemeDefault() {
    return true;
}

COLORREF ThemeWarmPageBackgroundColor() {
    return RGB(247, 243, 232);
}

COLORREF ThemeMainWindowBackgroundColor() {
    return RGB(255, 255, 255);
}

COLORREF ThemeControlBackgroundColor() {
    return RGB(255, 255, 255);
}

COLORREF ThemeChromeBackgroundColor() {
    return RGB(255, 255, 255);
}

COLORREF ThemeDocumentColors(COLORREF& bg) {
    bg = RGB(255, 255, 255);
    return RGB(0, 0, 0);
}

namespace tga {
bool HasSignature(const ByteSlice&) {
    return false;
}
Gdiplus::Bitmap* ImageFromData(const ByteSlice&) {
    return nullptr;
}
ByteSlice SerializeBitmap(HBITMAP) {
    return ByteSlice();
}
} // namespace tga

namespace webp {
bool HasSignature(const ByteSlice&) {
    return false;
}
Size SizeFromData(const ByteSlice&) {
    return Size();
}
Gdiplus::Bitmap* ImageFromData(const ByteSlice&) {
    return nullptr;
}
} // namespace webp

extern "C" char* sumatra_mermaid_render(const char*, size_t) {
    return nullptr;
}

extern "C" void sumatra_mermaid_free(char*) {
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

bool IsCachedOleOfficeDocx(const char*) {
    return false;
}

void ForgetCachedOleOfficeDocx(const char*) {
}

char* ConvertOleOfficeToDocx(const char*, char*, int) {
    return nullptr;
}

COLORREF GetDefaultAnnotationColor(AnnotationType type) {
    if (type == AnnotationType::Highlight) {
        return RGB(255, 255, 0);
    }
    if (type == AnnotationType::Underline || type == AnnotationType::StrikeOut || type == AnnotationType::Squiggly) {
        return RGB(0, 128, 0);
    }
    return RGB(255, 0, 0);
}

void OcrEnsurePageTextForSearch(EngineBase*, int) {
}

bool LookupAudioPlayOwned(u8* data, size_t, const char* ext) {
    (void)ext;
    free(data);
    return false;
}

void LookupAudioStop() {
}

bool LookupAudioIsPlaying() {
    return false;
}

char* DecodeSpeechMp3ToWave(const u8*, size_t, HANDLE, DWORD* waveSize) {
    if (waveSize) {
        *waveSize = 0;
    }
    return nullptr;
}

void LookupAudioSetPlayToken(u64) {
}

u64 LookupAudioPlayToken() {
    return 0;
}

bool PdfPageAudioPlayClip(Annotation*, u8*, size_t) {
    return false;
}

void EngineMupdfCollectEpubNotes(EngineBase*, const char*) {
}

EngineBase* CreateEngineKf8FromFile(const char*, int) {
    return nullptr;
}

bool IsEngineImageSupportedFileType(Kind) {
    return false;
}

EngineBase* CreateEngineImageFromFile(const char*) {
    return nullptr;
}

EngineBase* CreateEngineImageFromStream(IStream*) {
    return nullptr;
}

bool IsEngineImageDirSupportedFile(const char*, bool) {
    return false;
}

EngineBase* CreateEngineImageDirFromFile(const char*) {
    return nullptr;
}

bool IsEngineCbxSupportedFileType(Kind) {
    return false;
}

EngineBase* CreateEngineCbxFromFile(const char*, PasswordUI*, Kind, const char*) {
    return nullptr;
}

EngineBase* CreateEngineCbxFromStream(IStream*) {
    return nullptr;
}

bool IsEngineImages(EngineBase*) {
    return false;
}

bool IsEnginePsSupportedFileType(Kind) {
    return false;
}

EngineBase* CreateEnginePsFromFile(const char*) {
    return nullptr;
}

DisplayFilterParams GetDisplayFilterForController(DocController*) {
    return DisplayFilterParams{};
}

DisplayFilterParams GetDisplayFilterForTab(WindowTab*) {
    return DisplayFilterParams{};
}

void SetDisplayFilterForTab(WindowTab*, const DisplayFilterParams&, bool) {
}

void RestoreDisplayFilterForTab(WindowTab*, FileState*) {
}

bool DisplayFilterSupportedForEngine(EngineBase*) {
    return false;
}

bool DisplayFilterSupportedForTab(WindowTab*) {
    return false;
}

bool BlitWithDisplayFilter(HDC hdcDst, int xDst, int yDst, int dxDst, int dyDst, HDC hdcSrc, int xSrc, int ySrc,
                           int dxSrc, int dySrc, const DisplayFilterParams&) {
    if (dxDst != dxSrc || dyDst != dySrc) {
        return false;
    }
    return BitBlt(hdcDst, xDst, yDst, dxDst, dyDst, hdcSrc, xSrc, ySrc, SRCCOPY) != 0;
}

RenderedBitmap* CreateDisplayFilteredBitmap(RenderedBitmap*, const DisplayFilterParams&) {
    return nullptr;
}

void DrawRect(HDC hdc, const Rect& rect) {
    auto* dc = (MacDC*)hdc;
    if (!dc || dc->magic != kMacDcMagic) {
        return;
    }
    MacDib* dib = MacDibFromHandle(dc->bitmap);
    if (!dib) {
        return;
    }
    for (int x = rect.x; x < rect.x + rect.dx; x++) {
        for (int y = rect.y; y < rect.y + rect.dy; y++) {
            if (x == rect.x || y == rect.y || x == rect.x + rect.dx - 1 || y == rect.y + rect.dy - 1) {
                u8* p = MacDibPixelAt(dib, x, y);
                if (p && dib->bpp == 32) {
                    p[0] = p[1] = p[2] = 0;
                    p[3] = 0xFF;
                }
            }
        }
    }
}

void FillRect(HDC hdc, const Rect& rect, HBRUSH br) {
    auto* dc = (MacDC*)hdc;
    if (!dc || dc->magic != kMacDcMagic) {
        return;
    }
    MacDib* dib = MacDibFromHandle(dc->bitmap);
    auto* pen = (MacPen*)br;
    if (!dib || !pen || pen->magic != kMacPenMagic) {
        return;
    }
    COLORREF c = pen->color;
    for (int y = rect.y; y < rect.y + rect.dy; y++) {
        for (int x = rect.x; x < rect.x + rect.dx; x++) {
            u8* p = MacDibPixelAt(dib, x, y);
            if (p && dib->bpp == 32) {
                p[0] = (u8)(c & 0xFF);
                p[1] = (u8)((c >> 8) & 0xFF);
                p[2] = (u8)((c >> 16) & 0xFF);
                p[3] = 0xFF;
            }
        }
    }
}

void FillRect(HDC hdc, const Rect& rect, COLORREF col) {
    HBRUSH br = CreateSolidBrush(col);
    FillRect(hdc, rect, br);
    DeleteObject(br);
}

char* WordTocFormatUri(int pageNo, float x, float y) {
    if (pageNo < 1) {
        pageNo = 1;
    }
    int xi = (int)(x >= 0 ? x * 100.f + 0.5f : x * 100.f - 0.5f);
    int yi = (int)(y >= 0 ? y * 100.f + 0.5f : y * 100.f - 0.5f);
    return str::Format("sumatra-word-toc?p=%d&x=%d&y=%d", pageNo, xi, yi);
}

static int ParseIntAt(const char* s, const char** endOut) {
    int sign = 1;
    if (*s == '-') {
        sign = -1;
        s++;
    }
    int v = 0;
    while (*s >= '0' && *s <= '9') {
        v = v * 10 + (*s - '0');
        s++;
    }
    if (endOut) {
        *endOut = s;
    }
    return sign * v;
}

bool WordTocParseUri(const char* uri, int* pageNo, float* x, float* y) {
    if (pageNo) *pageNo = 0;
    if (x) *x = 0;
    if (y) *y = 0;
    if (!uri || !str::StartsWith(uri, "sumatra-word-toc?")) {
        return false;
    }
    const char* p = str::Find(uri, "p=");
    const char* xs = str::Find(uri, "x=");
    const char* ys = str::Find(uri, "y=");
    if (!p || !xs || !ys) {
        return false;
    }
    int page = ParseIntAt(p + 2, nullptr);
    int xi = ParseIntAt(xs + 2, nullptr);
    int yi = ParseIntAt(ys + 2, nullptr);
    if (page < 1) {
        return false;
    }
    if (pageNo) *pageNo = page;
    if (x) *x = xi / 100.f;
    if (y) *y = yi / 100.f;
    return true;
}

void WordTocModelFree(WordTocModel* m) {
    if (!m) return;
    DeletePdfTocEditNodes(m->roots);
    m->roots.Clear();
    m->active = false;
}

bool WordTocLoadStored(const char*, WordTocModel*) {
    return false;
}

bool WordTocWriteDocx(const char*, const char*, WordTocModel*, char** errOut) {
    if (errOut) {
        *errOut = str::Dup("Word table of contents writing is not supported on macOS yet.");
    }
    return false;
}

bool WordTocWriteClassicDoc(const char*, const char*, WordTocModel*, char** errOut) {
    if (errOut) {
        *errOut = str::Dup("Word is not available on macOS.");
    }
    return false;
}

extern "C" {
int RAROpenArchiveEx(void*) {
    return -1;
}
int RARCloseArchive(void*) {
    return -1;
}
int RARReadHeaderEx(void*, void*) {
    return -1;
}
int RARProcessFile(void*, int, const char*, const char*) {
    return -1;
}
void RARSetCallback(void*, void*, unsigned long long) {
}
void RARSetChangeVolProc(void*, void*) {
}
void RARSetProcessDataProc(void*, void*) {
}
void RARSetPassword(void*, const char*) {
}
}
