/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

struct DisplayModel;
struct EbookAnnotation;
struct EbookAnnotations;
struct WindowTab;
enum class AnnotationType;

bool CoverAnnotationsSupported(WindowTab* tab);
EbookAnnotation* CoverAnnotationsGetAt(WindowTab* tab, Point point);
bool CoverAnnotationsDeleteAt(WindowTab* tab, Point point);
bool CoverAnnotationsHitTest(WindowTab* tab, Point point);
EbookAnnotation* CoverAnnotationsHoverAt(WindowTab* tab, Point point);
void SetHoveredCover(WindowTab* tab, EbookAnnotation* cover);
void ToggleCoverVisibility(WindowTab* tab);
constexpr UINT_PTR kCoverAnimationTimer = 0x434F;
bool EbookAnnotationsSupported(WindowTab* tab);
EbookAnnotation* EbookAnnotationsCreateFromSelection(WindowTab* tab, AnnotationType type, COLORREF color);
EbookAnnotation* EbookAnnotationsCreateAt(WindowTab* tab, DisplayModel* dm, Point canvasPoint, AnnotationType type,
                                          COLORREF color);
EbookAnnotation* EbookAnnotationsCreateDragShape(WindowTab* tab, DisplayModel* dm, Point canvasStart, Point canvasEnd,
                                                 AnnotationType type);
EbookAnnotation* EbookAnnotationsCreateInkStroke(WindowTab* tab, DisplayModel* dm, int pageNo, PointF* points,
                                                 int nPoints, COLORREF color);
EbookAnnotation* EbookAnnotationsCreatePolyLine(WindowTab* tab, DisplayModel* dm, int pageNo, PointF* points,
                                                int nPoints, COLORREF color);
// One annotation, several strokes. counts[i] is the point count of stroke i.
EbookAnnotation* EbookAnnotationsCreateInkStrokes(WindowTab* tab, DisplayModel* dm, int pageNo, PointF* points,
                                                  const int* counts, int nStrokes, COLORREF color, int borderWidth);
// Photo signature: a stamp-sized mark that paints the PNG instead of a rubber stamp.
EbookAnnotation* EbookAnnotationsCreateSignatureImage(WindowTab* tab, DisplayModel* dm, int pageNo, RectF pageRect,
                                                      const u8* png, int pngLen);
EbookAnnotation* EbookAnnotationsCreateText(WindowTab* tab, DisplayModel* dm, Point canvasPoint, COLORREF color);
EbookAnnotation* EbookAnnotationsGetAt(WindowTab* tab, DisplayModel* dm, Point canvasPoint);
bool EbookAnnotationsHitTest(WindowTab* tab, DisplayModel* dm, Point canvasPoint);
bool EbookAnnotationsDeleteAt(WindowTab* tab, DisplayModel* dm, Point canvasPoint);
bool EbookAnnotationsDelete(WindowTab* tab, EbookAnnotation* annotation);
bool EbookAnnotationGetPageBounds(WindowTab* tab, DisplayModel* dm, EbookAnnotation* annotation, int* pageNoOut,
                                  RectF* boundsOut);
bool EbookAnnotationSetPageBounds(WindowTab* tab, DisplayModel* dm, EbookAnnotation* annotation, int pageNo,
                                  RectF bounds, bool save);
void EbookAnnotationsGetAll(WindowTab* tab, Vec<EbookAnnotation*>& annotationsOut);
AnnotationType EbookAnnotationGetType(EbookAnnotation* annotation);
int EbookAnnotationGetChapter(EbookAnnotation* annotation);
bool EbookAnnotationsSaveCopy(WindowTab* tab, HWND parent);
bool EbookAnnotationsLastSaveFailed(WindowTab* tab);
bool EbookAnnotationsRetrySave(WindowTab* tab);
bool EbookAnnotationsHasUnsavedChanges(WindowTab* tab);
// PDF engine changes or an unsaved ebook sidecar.
bool TabHasUnsavedAnnotations(WindowTab* tab);
const char* EbookAnnotationGetText(EbookAnnotation* annotation);
TempStr EbookAnnotationExcerptTemp(WindowTab* tab, EbookAnnotation* annotation);
const char* EbookAnnotationGetNote(EbookAnnotation* annotation);
const char* EbookAnnotationGetIcon(EbookAnnotation* annotation);
const char* EbookAnnotationGetAuthor(EbookAnnotation* annotation);
time_t EbookAnnotationGetCreated(EbookAnnotation* annotation);
time_t EbookAnnotationGetModified(EbookAnnotation* annotation);
COLORREF GetDefaultEbookPointAnnotationColor(AnnotationType type);
COLORREF EbookAnnotationGetColor(EbookAnnotation* annotation);
bool EbookAnnotationTextPlateTransparent(EbookAnnotation* annotation);
bool EbookAnnotationSetTextPlate(WindowTab* tab, EbookAnnotation* annotation, bool transparent, COLORREF color);
int EbookAnnotationGetOpacity(EbookAnnotation* annotation);
bool IsEbookRectangleOutline(EbookAnnotation* annotation);
bool EbookAnnotationSetNote(WindowTab* tab, EbookAnnotation* annotation, const char* note);
bool EbookAnnotationSetAuthor(WindowTab* tab, EbookAnnotation* annotation, const char* author);
bool EbookAnnotationSetIcon(WindowTab* tab, EbookAnnotation* annotation, const char* icon);
bool EbookAnnotationSetColor(WindowTab* tab, EbookAnnotation* annotation, COLORREF color);
bool EbookAnnotationSetOpacity(WindowTab* tab, EbookAnnotation* annotation, int opacity);
int EbookAnnotationGetFreeTextAlignment(EbookAnnotation* annotation);
const char* EbookAnnotationGetFreeTextFont(EbookAnnotation* annotation);
int EbookAnnotationGetFreeTextSize(EbookAnnotation* annotation);
int EbookAnnotationGetFreeTextBorderWidth(EbookAnnotation* annotation);
COLORREF EbookAnnotationGetFreeTextBorderColor(EbookAnnotation* annotation);
bool EbookAnnotationSetFreeTextBorderColor(WindowTab* tab, EbookAnnotation* annotation, COLORREF color);
bool EbookAnnotationGetFreeTextBackground(EbookAnnotation* annotation, COLORREF* colorOut);
// Same tint the page overlay uses, so the in-place editor matches the drawn note.
COLORREF EbookAnnotationDisplayColor(COLORREF color);
bool EbookAnnotationSetFreeTextAlignment(WindowTab* tab, EbookAnnotation* annotation, int alignment);
bool EbookAnnotationSetFreeTextFont(WindowTab* tab, EbookAnnotation* annotation, const char* font);
bool EbookAnnotationSetFreeTextSize(WindowTab* tab, EbookAnnotation* annotation, int size);
bool EbookAnnotationSetFreeTextBorderWidth(WindowTab* tab, EbookAnnotation* annotation, int width);
bool EbookAnnotationSetFreeTextBackground(WindowTab* tab, EbookAnnotation* annotation, bool transparent,
                                          COLORREF color);
int EbookAnnotationGetBorderWidth(EbookAnnotation* annotation);
// 0 keeps the text-height/16 stroke. Otherwise a width in points.
int EbookHighlightHeight(EbookAnnotation* annotation);
bool SetEbookHighlightHeight(WindowTab* tab, EbookAnnotation* annotation, int percent, bool preview = false);
float EbookWaveHeight(EbookAnnotation* annotation);
bool SetEbookWaveHeight(WindowTab* tab, EbookAnnotation* annotation, float pt, bool preview = false);
bool EbookWaveJagged(EbookAnnotation* annotation);
bool SetEbookWaveShape(WindowTab* tab, EbookAnnotation* annotation, bool jagged);
float EbookAnnotationGetLineWidthPt(EbookAnnotation* annotation);
bool EbookAnnotationSetLineWidthPt(WindowTab* tab, EbookAnnotation* annotation, float pt);
// Text height / 16, for placing the slider when no point width is stored.
float EbookAnnotationMarkupAutoPt(WindowTab* tab, EbookAnnotation* annotation);
int EbookAnnotationCreationBorderWidth(AnnotationType type);
int EbookAnnotationGetLineStart(EbookAnnotation* annotation);
int EbookAnnotationGetLineEnd(EbookAnnotation* annotation);
bool EbookAnnotationGetInteriorColor(EbookAnnotation* annotation, COLORREF* colorOut);
bool EbookAnnotationSetBorderWidth(WindowTab* tab, EbookAnnotation* annotation, int width);
bool EbookAnnotationSetLineEnds(WindowTab* tab, EbookAnnotation* annotation, int start, int end);
bool EbookAnnotationSetInteriorColor(WindowTab* tab, EbookAnnotation* annotation, bool transparent, COLORREF color);
int EbookAnnotationGetPageNo(WindowTab* tab, EbookAnnotation* annotation);
void RememberEbookDrawStyle(EbookAnnotation* annotation);
void AdoptEbookDrawStyle(EbookAnnotation* annotation);
bool EbookAnnotationsExportNotes(WindowTab* tab, HWND hwndParent);
// Owned JSON for the annotation exchange file. nullptr when there is nothing to export.
char* EbookAnnotationsBuildExchange(WindowTab* tab);
// Added count. -1 if the JSON cannot be read, -2 if it belongs to a PDF.
int EbookAnnotationsMergeExchange(WindowTab* tab, const char* json, int* skippedOut);
void EbookAnnotationsPaintPage(WindowTab* tab, HDC hdc, DisplayModel* dm, int pageNo);
// Text-note or rubber-stamp art in screen pixels, for the click-to-place cursor.
void PaintEbookPlaceIcon(WindowTab* tab, HDC hdc, Rect screen, AnnotationType type, COLORREF color, const char* icon);
void PaintTextMarkupOverlay(HDC hdc, Rect canvasRc, AnnotationType type, COLORREF color, Vec<Rect>& screenRects,
                            int opacity = 100, bool underlineBelowText = false, float lineWidthPx = 0,
                            float pixelsPerPoint = 1.f, float waveHeight = 3.f, bool waveJagged = false);
// Drop cached page/anchor maps after reflow or theme changes.
void EbookAnnotationsInvalidateLayoutCaches(WindowTab* tab);
void EbookAnnotationsFree(EbookAnnotations* annotations);
