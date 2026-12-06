/* Shared 24x24 geometry for the eight text-note icons.
 * currentColor is replaced with the theme color in the UI, and with the
 * annotation color when a PDF appearance stream is built.
 * Included from src/Annotation.cpp and mupdf/source/pdf/pdf-appearance.c.
 */
static const char kAnnotIconSvg_Comment[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" "
    "stroke=\"currentColor\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\">"
    "<path d=\"M7.9 20A9 9 0 1 0 4 16.1L2 22Z\"/>"
    "</svg>";

static const char kAnnotIconSvg_Caret[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" "
    "stroke=\"currentColor\" stroke-width=\"1.8\" stroke-linecap=\"round\" stroke-linejoin=\"round\">"
    "<path d=\"M5 19 L12 5 L19 19\"/>"
    "</svg>";

static const char kAnnotIconSvg_Help[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" "
    "stroke=\"currentColor\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\">"
    "<circle cx=\"12\" cy=\"12\" r=\"10\"/>"
    "<path d=\"M9.09 9a3 3 0 0 1 5.83 1c0 2-3 3-3 3\"/>"
    "<path d=\"M12 17h.01\"/>"
    "</svg>";

static const char kAnnotIconSvg_Insert[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" "
    "stroke=\"currentColor\" stroke-width=\"1.8\" stroke-linecap=\"round\" stroke-linejoin=\"round\">"
    "<path d=\"M5 17 L12 7 L19 17 Z\" fill=\"currentColor\" stroke=\"none\"/>"
    "</svg>";

static const char kAnnotIconSvg_Key[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" "
    "stroke=\"currentColor\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\">"
    "<path d=\"M2.586 17.414A2 2 0 0 0 2 18.828V21a1 1 0 0 0 1 1h4a1 1 0 0 0 1-1v-1a1 1 0 0 1 1-1h1a1 1 0 0 0 "
    "1-1v-1a1 1 0 0 1 1-1h.172a2 2 0 0 0 1.414-.586l.814-.814a6.5 6.5 0 1 0-4-4z\"/>"
    "<circle cx=\"16.5\" cy=\"7.5\" r=\".5\" fill=\"currentColor\"/>"
    "</svg>";

static const char kAnnotIconSvg_NewParagraph[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" "
    "stroke=\"currentColor\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\">"
    "<path d=\"M9 10 4 15l5 5\"/>"
    "<path d=\"M20 4v7a4 4 0 0 1-4 4H4\"/>"
    "</svg>";

static const char kAnnotIconSvg_Note[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" "
    "stroke=\"currentColor\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\">"
    "<rect x=\"4\" y=\"2\" width=\"16\" height=\"20\" rx=\"2\"/>"
    "<path d=\"M2 6h4M2 10h4M2 14h4M2 18h4M9 8h7M9 12h7M9 16h4\"/>"
    "</svg>";

static const char kAnnotIconSvg_Paragraph[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" "
    "stroke=\"currentColor\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\">"
    "<path d=\"M13 4v16M17 4v16M19 4H9.5a4.5 4.5 0 0 0 0 9H13\"/>"
    "</svg>";

#ifndef ANNOT_TEXT_ICON_NO_LOOKUP
static const char* AnnotTextIconSvgNamed(const char* name) {
    if (!name || !name[0]) {
        return kAnnotIconSvg_Comment;
    }
    if (!strcmp(name, "Comment")) {
        return kAnnotIconSvg_Comment;
    }
    if (!strcmp(name, "Caret")) {
        return kAnnotIconSvg_Caret;
    }
    if (!strcmp(name, "Help")) {
        return kAnnotIconSvg_Help;
    }
    if (!strcmp(name, "Insert")) {
        return kAnnotIconSvg_Insert;
    }
    if (!strcmp(name, "Key")) {
        return kAnnotIconSvg_Key;
    }
    if (!strcmp(name, "NewParagraph")) {
        return kAnnotIconSvg_NewParagraph;
    }
    if (!strcmp(name, "Paragraph")) {
        return kAnnotIconSvg_Paragraph;
    }
    if (!strcmp(name, "Note")) {
        return kAnnotIconSvg_Note;
    }
    return kAnnotIconSvg_Note;
}
#endif
