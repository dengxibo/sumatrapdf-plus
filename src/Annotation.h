/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: Simplified BSD (see COPYING.BSD) */

// TODO: not quite happy how those functions are split among
// Annotation.cpp, EngineMupdf.cpp and EditAnnotations.cpp

// Keep in sync with pdf_write_squiggly_appearance.
// Peak-to-trough, in points. The sine wavelength is four of these.
// The sawtooth is the older 45° teeth, one slope as wide as it is tall.
// The crest stays three points above the baseline.
constexpr float kSquigglyStepPt = 3.f;
constexpr float kSquigglyWavelengths = 4.f;
inline float ValidWaveHeight(float pt) {
    return pt >= 1.f && pt <= 6.f ? pt : kSquigglyStepPt;
}

// for fast conversions, must match the order of pdf_annot_type enum in annot.h
enum class AnnotationType {
    Text,
    Link,
    FreeText,
    Line,
    Square,
    Circle,
    Polygon,
    PolyLine,
    Highlight,
    Underline,
    Squiggly,
    StrikeOut,
    Redact,
    Stamp,
    Caret,
    Ink,
    Popup,
    FileAttachment,
    Sound,
    Movie,
    RichMedia,
    Widget,
    Screen,
    PrinterMark,
    TrapNet,
    Watermark,
    ThreeD,
    Projection,
    Last = Projection,
    Cover,         // Reader annotation, never passed to the PDF annotation API.
    SquareOutline, // PDF rectangle outline tool and style key, stored as a Square.
    Unknown = -1
};

enum class AnnotationChange {
    Add,
    Remove,
    Modify,
};

class EngineMupdf;
extern "C" struct pdf_annot;

extern const char* gAnnotationTextIcons;
extern const char* gStampIcons;

// an user annotation on page
// It abstracts over pdf_annot so that we don't have to
// inlude mupdf to include Annotation
struct Annotation {
    // common to both smx and pdf
    AnnotationType type = AnnotationType::Unknown;
    int pageNo = -1;

    // in page coordinates
    RectF bounds = {};

    EngineMupdf* engine = nullptr;
    pdf_annot* pdfannot = nullptr; // not owned

    Annotation() = default;
    ~Annotation();
};

struct AnnotCreateArgs {
    AnnotationType annotType = AnnotationType::Unknown;
    // the following are set depending on type of the annotation
    ParsedColor col;
    // bgCol for free text
    ParsedColor bgCol;
    // interior color (fill) for shapes like Square, Circle, Line
    ParsedColor interiorCol;
    // opacity for free text, 0-100, 0-fully transparent (invisible), 100-fully opaque
    // if 100 we don't actually set it (it's the default)
    int opacity = 100;
    bool copyToClipboard = false;
    // for free text, < 0 means not given
    int textSize = -1;
    // for free text, < 0 means not given
    int borderWidth = -1;
    bool setContentToSelection = false;
    TempStr content = nullptr;
};

int PageNo(Annotation*);
RectF GetBounds(Annotation*);
RectF GetRect(Annotation*);
void SetRect(Annotation*, RectF, bool resetRectDiff = false);
// The annotation by itself, at the page zoom. 32bpp top-down BGRA, premultiplied
// alpha. Caller DeleteObject. nullptr if it cannot be drawn quickly.
HBITMAP RenderAnnotationPreviewBitmap(Annotation* annot, float zoom, int rotation, Point* bitmapOrigin = nullptr);
// Page pixels for pageRect with this annotation left out. 32bpp top-down.
// Caller DeleteObject. nullptr if it cannot be rendered.
HBITMAP RenderPagePatchHidingAnnotation(Annotation* annot, float zoom, int rotation, RectF pageRect);
// Page size of a text-note icon, in PDF points. EPUB notes use the same box.
// pdf-appearance.c uses the same 18.
constexpr float kAnnotTextIconSidePt = 18.f;
// 24x24 text-note geometry. currentColor is still in the SVG.
const char* AnnotationTextIconSvg(const char* name);
// 32bpp top-down BGRA, premultiplied alpha, transparent outside the strokes.
// Caller DeleteObject. nullptr if the name cannot be drawn.
HBITMAP RenderAnnotationTextIconBitmap(const char* name, int sizePx, COLORREF color);
HBITMAP RenderAnnotationIconPreviewBitmap(EngineMupdf* engine, int pageNo, AnnotationType type, COLORREF color,
                                          const char* iconName, int size, int lineEnding = -1, bool lineStart = false);
// The icon a click will drop, at the page zoom, so the cursor preview matches the mark.
HBITMAP RenderPlaceIconBitmap(EngineMupdf* engine, int pageNo, AnnotationType type, const char* iconName,
                              COLORREF color, float zoom);
HBITMAP RenderAnnotationIconPreviewBitmap(Annotation* annot, const char* iconName, int size, int lineEnding = -1,
                                          bool lineStart = false);
void SetLine(Annotation*, PointF a, PointF b);
void SetQuadPointsAsRect(Annotation*, const Vec<RectF>&, bool followTextDirection = false);
// Vec<Annotation*> FilterAnnotationsForPage(Vec<Annotation*>* annots, int pageNo);

// EditAnnotations.cpp
const char* Author(Annotation*);
bool AnnotationHasAuthor(Annotation*);
bool SetAuthor(Annotation*, const char*);
void SetModificationDate(Annotation*, time_t);
time_t ModificationDate(Annotation*);
int PopupId(Annotation*); // -1 if not exist
TempStr AnnotationReadableNameTemp(AnnotationType tp);
AnnotationType Type(Annotation*);

const char* DefaultAppearanceTextFont(Annotation*);
PdfColor DefaultAppearanceTextColor(Annotation*);
int DefaultAppearanceTextSize(Annotation*);
TempStr Contents(Annotation*);
PdfColor GetColor(Annotation*);      // kColorUnset if no color
PdfColor InteriorColor(Annotation*); // kColorUnset if no color
int Quadding(Annotation*);
int BorderWidth(Annotation*);
float BorderWidthF(Annotation*);
// Older builds stored a free-text border of 0 as a 0.15 hairline. Rewrite that to 0.
bool ClearFreeTextHairlineBorder(Annotation*);
bool GetLinePoints(Annotation*, PointF& a, PointF& b);
void GetInkStrokes(Annotation*, Vec<PointF>& points, Vec<int>& counts);
void GetPolyLineVertices(Annotation*, Vec<PointF>& points);
const char* IconName(Annotation*); // empty() if no icon
int Opacity(Annotation*);
void GetLineEndingStyles(Annotation*, int* start, int* end);

void SetDefaultAppearanceTextFont(Annotation*, const char*);
void SetDefaultAppearanceTextSize(Annotation*, int);
void SetDefaultAppearanceTextColor(Annotation*, PdfColor);
bool SetContents(Annotation*, const char*);
bool SetColor(Annotation*, PdfColor);
bool SetInteriorColor(Annotation*, PdfColor);
bool SetQuadding(Annotation*, int);
void SetBorderWidth(Annotation*, int);
void SetBorderWidthFloat(Annotation*, float);
// Independent of text color. Missing key keeps the legacy text-colored stroke.
bool FreeTextBorderColorIsExplicit(Annotation*);
PdfColor FreeTextBorderColor(Annotation*);
void SetFreeTextBorderColor(Annotation*, PdfColor);
// User-chosen font only. Opening a file or syncing a control must not call this.
void NoteFreeTextFontUsed(const char* family);
int GetFreeTextRecentFonts(const char** out, int cap);
void SetOpacity(Annotation*, int);
void SetIconName(Annotation*, const char*);
void SetLineEndStyles(Annotation*, int end);
void SetLineStartStyles(Annotation*, int start);

void DeleteAnnotation(Annotation*);
bool AnnotationCanBeMoved(AnnotationType);
bool AnnotationCanBeResized(AnnotationType);
bool AnnotationContentsEqual(Annotation*, const char* text);
bool AnnotationSupportsColor(AnnotationType);
bool AnnotationSupportsOpacity(AnnotationType);
bool AnnotationSupportsFractionalBorder(AnnotationType);
bool IsPdfTextMarkupAnnotation(AnnotationType);
bool IsPdfTextMarkupAnnotation(Annotation* annot);
// Underline, squiggly, and strikeout. Highlight is a filled band.
bool IsMarkupLineAnnotation(AnnotationType);
TempStr MarkupTextTemp(Annotation* annot);
Vec<RectF> GetQuadPointsAsRect(Annotation*);
bool AnnotationSupportsBorder(AnnotationType);
bool AnnotationSupportsInteriorColor(AnnotationType);

AnnotationType CmdIdToAnnotationType(int cmdId);

// Play embedded audio from a PDF Sound/RichMedia/Screen annotation. Returns false if no playable sound.
bool PlaySoundAnnotation(Annotation* annot);

// Copies the annotation's audio. Caller frees *dataOut with free().
bool AnnotationCopyEmbeddedAudio(Annotation* annot, u8** dataOut, size_t* sizeOut);
// Stable id for the clip, or 0 when the annotation has no PDF object.
u64 AnnotationEmbeddedAudioToken(Annotation* annot);

bool AnnotationSupportsMediaPlayback(AnnotationType tp);

const char* DefaultStampIconName();
void RememberStampIconName(const char* name);

// Color of a new annotation after the settings file is deleted.
COLORREF FactoryAnnotationColor(AnnotationType type);
// PDF stroke width, in points, that lands on a 2px screen stroke at this zoom.
float NewStrokeWidthPoints(float zoom);

// Last drawn annotation of each type. The next draw of that type uses it.
constexpr u32 kDrawStyleColor = 1u << 0;
constexpr u32 kDrawStyleBorder = 1u << 1;
constexpr u32 kDrawStyleOpacity = 1u << 2;
constexpr u32 kDrawStyleInterior = 1u << 3;
constexpr u32 kDrawStyleLineEnds = 1u << 4;
constexpr u32 kDrawStyleIcon = 1u << 5;
constexpr u32 kDrawStyleFont = 1u << 6;
constexpr u32 kDrawStyleTextSize = 1u << 7;
constexpr u32 kDrawStyleAlign = 1u << 8;
constexpr u32 kDrawStyleBorderColor = 1u << 9;
constexpr u32 kDrawStyleBackground = 1u << 10;

constexpr u32 kDrawStyleWave = 1u << 11;
constexpr u32 kDrawStyleHighlightHeight = 1u << 12;
constexpr u32 kDrawStyleWaveShape = 1u << 13;

inline int ValidHighlightHeight(int percent) {
    return percent >= 50 && percent <= 150 ? percent : 100;
}

inline RectF HighlightVisualRect(RectF r, int percent) {
    float height = r.dy * (ValidHighlightHeight(percent) / 100.f);
    r.y += (r.dy - height) * 0.5f;
    r.dy = height;
    return r;
}

struct AnnotDrawStyle {
    int highlightHeight = 100;
    float waveHeight = kSquigglyStepPt;
    // false: smooth sine. true: the sharp sawtooth used to match Foxit.
    bool waveJagged = false;
    AnnotationType type = AnnotationType::Unknown;
    u32 flags = 0;
    COLORREF color = 0;
    float border = 1.f;
    int opacityPercent = 100;
    bool interiorTransparent = true;
    COLORREF interior = 0;
    int lineStart = 0;
    int lineEnd = 0;
    char icon[64]{};
    char font[96]{};
    int textSize = 21;
    int align = 0;
    COLORREF borderColor = 0;
    bool backgroundTransparent = true;
    COLORREF background = 0;
    // Text notes and carets. Set when the user has chosen a plate, including none.
    bool colorTransparent = false;
    bool colorPlateKnown = false;
};

bool FindAnnotDrawStyle(AnnotationType type, AnnotDrawStyle* out);
// false: a text note or caret has no plate. true: *colorOut is the plate color.
bool TextNotePlateColor(AnnotationType type, COLORREF* colorOut);
void SaveAnnotDrawStyle(const AnnotDrawStyle& style);
// Last color used for this markup type. Falls back to FactoryAnnotationColor.
COLORREF MarkupColorOrDefault(AnnotationType type);
void RememberMarkupColor(AnnotationType type, COLORREF color);
// Drops the remembered color so the next mark uses the built-in default.
void ClearAnnotDrawStyleColor(AnnotationType type);
void ForceAnnotationColor(Annotation* annot, COLORREF color);
bool IsPdfRectangleOutline(Annotation* annot);
void RememberPdfDrawStyle(Annotation* annot);
void ApplyRememberedPdfDrawStyle(Annotation* annot);
// Underline, squiggly, and strikeout share this range. 0 keeps Acrobat's
// text-height/16 stroke. A positive value is the stroke width in points.
constexpr float kMarkupLinePtMin = 0.25f;
constexpr float kMarkupLinePtMax = 6.f;
constexpr int kMarkupLinePtSteps = 4;

inline float ClampMarkupLinePt(float pt) {
    if (pt < kMarkupLinePtMin) {
        return kMarkupLinePtMin;
    }
    if (pt > kMarkupLinePtMax) {
        return kMarkupLinePtMax;
    }
    return pt;
}

inline int MarkupLinePtPos(float pt) {
    return (int)(ClampMarkupLinePt(pt) * (float)kMarkupLinePtSteps + 0.5f);
}

inline float MarkupLinePtFromPos(int pos) {
    int maxPos = (int)(kMarkupLinePtMax * (float)kMarkupLinePtSteps + 0.5f);
    if (pos < 1) {
        pos = 1;
    }
    if (pos > maxPos) {
        pos = maxPos;
    }
    return (float)pos / (float)kMarkupLinePtSteps;
}

inline int MarkupLinePtPosMax() {
    return (int)(kMarkupLinePtMax * (float)kMarkupLinePtSteps + 0.5f);
}

// 0 when this mark still uses the text-height/16 stroke.
float MarkupLineWidthPt(Annotation* annot);
// Text height / 16, for placing the slider when no point width is stored.
float MarkupLineAutoPt(Annotation* annot);
// pt below the minimum removes the custom width.
void SetMarkupLineWidthPt(Annotation* annot, float pt);
// pt below the minimum clears the remembered width for this line type.
int PdfHighlightHeight(Annotation* annot);
void SetPdfHighlightHeight(Annotation* annot, int percent);
void RememberHighlightHeight(int percent);
float PdfWaveHeight(Annotation* annot);
void SetPdfWaveHeight(Annotation* annot, float pt);
void RememberWaveHeight(float pt);
bool PdfWaveJagged(Annotation* annot);
void SetPdfWaveShape(Annotation* annot, bool jagged);
void RememberWaveShape(bool jagged);
void RememberMarkupLineWidth(AnnotationType type, float pt);
// font is Helv/Cour/TiRo; size 0 leaves size; width and height below 8 leave the box size
const char* FreeTextPresetFont();
const char* FreeTextFontLabel(const char* font);
const WCHAR* FreeTextWindowsFace(const char* font);
void RememberFreeTextPreset(const char* font, int size, float width, float height);
void ResetFreeTextPreset();

// Margin note. Quiet dark type, no paper fill and no frame, until a style is chosen.
constexpr const char* kFreeTextPresetFont = "Microsoft YaHei UI";
constexpr const char* kFreeTextPresetFontFallback = "Microsoft YaHei";
constexpr int kFreeTextPresetSize = 14;
constexpr int kFreeTextPresetBorderWidth = 0;
constexpr COLORREF kFreeTextPresetInk = RGB(0x3F, 0x3A, 0x36);
constexpr COLORREF kFreeTextPresetPaper = RGB(0xF4, 0xEF, 0xE6);
constexpr COLORREF kFreeTextPresetRule = RGB(0xD9, 0xD0, 0xC3);

// A click starts a caret-sized box. Typing grows it; a drag still sets its own rectangle.
inline SizeF FreeTextClickBoxSize(int fontSize) {
    float em = (float)(fontSize < 8 ? 8 : fontSize);
    return {em * 2.4f, em * 1.85f};
}
SizeF GetDefaultStampSize();
