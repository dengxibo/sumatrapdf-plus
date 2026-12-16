/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: Simplified BSD (see COPYING.BSD) */

struct EditAnnotationsWindow;
struct MainWindow;
struct WindowTab;
struct Annotation;
struct EbookAnnotation;
struct StrBuilder;
struct DropDown;
enum class AnnotationType;
using PdfColor = uint64_t;

enum class EditAnnotFocus {
    Default,
    Edit,
    List,
};

void ShowEditAnnotationsWindow(WindowTab*, Annotation*, EditAnnotFocus focus = EditAnnotFocus::Default,
                               bool revealInSidebar = true);
HWND EditAnnotationsSidebarHwnd(WindowTab* tab);
bool AnnotationsSidebarIsShowing(WindowTab* tab);
void SyncEditAnnotationsSidebar(MainWindow* win, bool show);
bool CloseAndDeleteEditAnnotationsWindow(WindowTab*);
void DeleteAnnotationAndUpdateUI(WindowTab*, Annotation*);
void SetSelectedAnnotation(WindowTab*, Annotation*, bool isNew = false, EditAnnotFocus focus = EditAnnotFocus::Default,
                           bool repaintOnly = false);
void UpdateAnnotationsList(EditAnnotationsWindow*);
// Sidebar rows point into the engine. Call this before that engine is deleted.
void ClearAnnotationSidebarForReload(WindowTab* tab);
void RefilterAnnotationsSidebar(WindowTab* tab);
void FocusEditAnnotationsList(WindowTab* tab);
// delta +1 = next, -1 = previous. Uses the filtered sidebar list order.
bool GoToAdjacentAnnotation(WindowTab* tab, int delta);
// Deletes the current sidebar selection (one or many). PDF and ebook.
bool DeleteSelectedSidebarAnnotations(WindowTab* tab);
bool SelectAllInAnnotationList(HWND hwnd);
void RefreshPdfCoverAnnotationsList(WindowTab* tab);
void NotifyAnnotationsChanged(EditAnnotationsWindow*);
// After a note is edited outside the sidebar, refresh the open contents box.
void RefreshAnnotationContentsIfSelected(WindowTab* tab, Annotation* annot);
void RefreshAnnotationColorIfSelected(WindowTab* tab, Annotation* annot);
void RefreshEditAnnotationsWindowsTheme();
void DockOpenEditAnnotationsWindows(MainWindow* win);
void CloseEditAnnotationsWindowsForDpiMove(MainWindow* win);
void ReopenEditAnnotationsWindowsAfterDpiMove(MainWindow* win);
bool TestPdfAnnotationAppearance(MainWindow* win, const char* outputDir);
bool PdfAnnotationsExportNotes(WindowTab* tab, HWND hwndParent);
void PaintPdfMarkupOverlayPage(WindowTab* tab, HDC hdc, DisplayModel* dm, int pageNo);
void PaintPdfFreeTextResizePreview(HDC hdc, DisplayModel* dm, Annotation* annot);
void PaintPdfMarkupNoteBadgesPage(WindowTab* tab, HDC hdc, DisplayModel* dm, int pageNo);
Annotation* PdfMarkupNoteBadgeAt(WindowTab* tab, DisplayModel* dm, Point pt);
// Highlight, underline, squiggly, strikeout, and the shape tools. Text notes
// open on double-click too. Free text keeps its own in-place editor.
bool AnnotationTypeOpensNoteOnDoubleClick(AnnotationType type);
// Rectangle, circle, stamp, line, polyline, and ink. Text notes are already an icon.
bool AnnotationTypeShowsNoteBadge(AnnotationType type);
// Folded note at the end of a markup line. Size tracks the line box, which is
// already in screen pixels, so the mark grows with zoom and with the type.
Rect MarkupNoteBadgeRect(HWND hwndDpi, Rect lineRect);
void PaintMarkupNoteBadge(HDC hdc, HWND hwndDpi, Rect lineRect, COLORREF color);
// Fixed page size (about 12pt tall) placed up and to the right of `anchor`.
// Zoom is pixels per page point, so the sheet grows when the page is magnified.
Rect ShapeNoteBadgeRect(HWND hwndDpi, float zoom, Point anchor);
void PaintMarkupNoteBadgeInRect(HDC hdc, Rect rc, COLORREF color);
void ClearPdfMarkupOverlayForPage(WindowTab* tab, int pageNo);
void ClearPdfMarkupOverlays(WindowTab* tab);
void RemovePdfMarkupOverlayAnnot(WindowTab* tab, Annotation* annot);
void ClearPdfDeletedAnnotCovers(WindowTab* tab);
void ClearPdfDeletedAnnotCoversForPage(WindowTab* tab, int pageNo);
void PaintPdfDeletedAnnotCoversPage(WindowTab* tab, HDC hdc, DisplayModel* dm, int pageNo);
bool IsPdfAnnotContentsEditFocused(HWND msgHwnd = nullptr);

const char* GetPdfAnnotationColorNames();
const char* GetKnownColorName(PdfColor c);
COLORREF ColorRefFromPdfAnnotationColor(PdfColor c);
PdfColor PdfAnnotationColorFromColorRef(COLORREF c);
void FillAnnotationColorDropDown(DropDown* w, COLORREF col, StrBuilder& customColor);
COLORREF GetAnnotationColorFromDropDown(const char* item);
COLORREF GetDefaultAnnotationColor(AnnotationType type);

// The next free-text editor grows with the text. A dragged rectangle does not.
void SetFreeTextCreateHugs(bool hugs);
bool StartFreeTextInPlaceEdit(MainWindow*, Annotation*);
bool StartFreeTextInPlaceEditAt(MainWindow*, Point);
bool IsEditingFreeTextInPlace(MainWindow* win = nullptr);
// True while the in-place editor is the given PDF or ebook free-text box.
bool FreeTextInPlaceEditMatches(Annotation* annot, EbookAnnotation* ebook);
bool IsFreeTextInPlaceEditFocused(HWND hwnd = nullptr);
void EndFreeTextInPlaceEdit(bool accept);
void EndFreeTextInPlaceEditForTab(WindowTab*, bool accept);
void RepositionFreeTextInPlaceEdit(MainWindow*);
HBRUSH FreeTextInPlaceEditCtlColor(HWND, HDC);

bool StartEbookFreeTextInPlaceEdit(MainWindow*, EbookAnnotation*);
