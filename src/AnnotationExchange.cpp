/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/FileUtil.h"
#include "utils/JsonParser.h"
#include "utils/Log.h"
#include "utils/ScopedWin.h"
#include "utils/WinUtil.h"

#include "wingui/UIModels.h"

#include "Annotation.h"
#include "AnnotationExchange.h"
#include "AppDialogTheme.h"
#include "DocController.h"
#include "Settings.h"
#include "EbookAnnotations.h"
#include "EngineBase.h"
#include "EngineAll.h"
#include "EditAnnotations.h"
#include "EditEbookAnnotations.h"
#include "MainWindow.h"
#include "Notifications.h"
#include "SumatraPDF.h"
#include "Translations.h"
#include "WindowTab.h"

static void Note(HWND parent, const char* msg) {
    ShowTemporaryNotification(parent, msg, kNotif5SecsTimeOut);
}

static void Warn(HWND parent, const char* msg) {
    ShowWarningNotification(parent, msg, kNotif5SecsTimeOut);
}

static void AppendJsonString(StrBuilder& out, const char* value) {
    out.AppendChar('"');
    if (value) {
        const u8* p = (const u8*)value;
        while (*p) {
            u8 c = *p++;
            switch (c) {
                case '"':
                    out.Append("\\\"");
                    break;
                case '\\':
                    out.Append("\\\\");
                    break;
                case '\n':
                    out.Append("\\n");
                    break;
                case '\r':
                    out.Append("\\r");
                    break;
                case '\t':
                    out.Append("\\t");
                    break;
                default:
                    if (c < 0x20) {
                        out.AppendFmt("\\u%04x", (uint)c);
                    } else {
                        out.AppendChar((char)c);
                    }
                    break;
            }
        }
    }
    out.AppendChar('"');
}

static bool PdfTab(WindowTab* tab) {
    EngineBase* engine = tab ? tab->GetEngine() : nullptr;
    return engine && EngineSupportsAnnotations(engine);
}

static const char* PdfTypeName(Annotation* annot) {
    if (IsPdfRectangleOutline(annot)) {
        return "squareOutline";
    }
    switch (annot->type) {
        case AnnotationType::Underline:
            return "underline";
        case AnnotationType::Squiggly:
            return "squiggly";
        case AnnotationType::StrikeOut:
            return "strikeout";
        case AnnotationType::Text:
            return "text";
        case AnnotationType::FreeText:
            return "freeText";
        case AnnotationType::Stamp:
            return "stamp";
        case AnnotationType::Caret:
            return "caret";
        case AnnotationType::Line:
            return "line";
        case AnnotationType::Square:
            return "square";
        case AnnotationType::Circle:
            return "circle";
        case AnnotationType::Ink:
            return "ink";
        case AnnotationType::PolyLine:
            return "polyLine";
        case AnnotationType::Highlight:
            return "highlight";
        default:
            return nullptr;
    }
}

static bool PdfMarkCanExport(Annotation* annot) {
    if (!annot || !PdfTypeName(annot)) {
        return false;
    }
    if (annot->type == AnnotationType::Stamp && str::IsEmpty(IconName(annot))) {
        return false;
    }
    return true;
}

static char* BuildPdfExchange(WindowTab* tab) {
    EngineBase* engine = tab->GetEngine();
    Vec<Annotation*> annots;
    EngineMupdfGetAnnotations(engine, annots);
    StrBuilder out;
    out.Append(
        "{\n  \"format\": \"sumatrapdf-annotations\",\n  \"version\": 1,\n  \"kind\": \"pdf\",\n  "
        "\"annotations\": [");
    bool any = false;
    for (Annotation* annot : annots) {
        if (!PdfMarkCanExport(annot)) {
            continue;
        }
        out.Append(any ? ",\n    {" : "\n    {");
        any = true;
        out.Append("\n      \"type\": ");
        AppendJsonString(out, PdfTypeName(annot));
        RectF rc = GetRect(annot);
        out.AppendFmt(",\n      \"page\": %d,\n      \"rect\": [%.3f, %.3f, %.3f, %.3f]", annot->pageNo, rc.x, rc.y,
                      rc.dx, rc.dy);
        PdfColor color = annot->type == AnnotationType::FreeText ? DefaultAppearanceTextColor(annot) : GetColor(annot);
        if (color) {
            out.AppendFmt(",\n      \"color\": %u", (uint)color);
        }
        out.AppendFmt(",\n      \"opacity\": %d", Opacity(annot));
        if (annot->type == AnnotationType::FreeText || annot->type == AnnotationType::Line ||
            annot->type == AnnotationType::Square || annot->type == AnnotationType::Circle ||
            annot->type == AnnotationType::Ink || annot->type == AnnotationType::PolyLine) {
            out.AppendFmt(",\n      \"border\": %.2f", (double)BorderWidthF(annot));
        }
        if (annot->type == AnnotationType::FreeText) {
            PdfColor bg = GetColor(annot);
            if (bg) {
                out.AppendFmt(",\n      \"background\": %u", (uint)bg);
            }
            if (FreeTextBorderColorIsExplicit(annot)) {
                out.AppendFmt(",\n      \"borderColor\": %u", (uint)FreeTextBorderColor(annot));
            }
            const char* fontName = DefaultAppearanceTextFont(annot);
            if (!str::IsEmpty(fontName)) {
                out.Append(",\n      \"font\": ");
                AppendJsonString(out, fontName);
            }
            out.AppendFmt(",\n      \"textSize\": %d,\n      \"align\": %d", DefaultAppearanceTextSize(annot),
                          Quadding(annot));
        }
        if (annot->type == AnnotationType::Line || annot->type == AnnotationType::Square ||
            annot->type == AnnotationType::Circle) {
            PdfColor interior = InteriorColor(annot);
            if (interior) {
                out.AppendFmt(",\n      \"interior\": %u", (uint)interior);
            }
        }
        if (annot->type == AnnotationType::Line) {
            PointF a{}, b{};
            if (GetLinePoints(annot, a, b)) {
                out.AppendFmt(",\n      \"line\": [%.3f, %.3f, %.3f, %.3f]", a.x, a.y, b.x, b.y);
            }
            int start = 0, end = 0;
            GetLineEndingStyles(annot, &start, &end);
            out.AppendFmt(",\n      \"lineStart\": %d,\n      \"lineEnd\": %d", start, end);
        }
        if (annot->type == AnnotationType::Text || annot->type == AnnotationType::Stamp) {
            const char* icon = IconName(annot);
            if (!str::IsEmpty(icon)) {
                out.Append(",\n      \"icon\": ");
                AppendJsonString(out, icon);
            }
        }
        if (IsPdfTextMarkupAnnotation(annot)) {
            Vec<RectF> quads = GetQuadPointsAsRect(annot);
            if (quads.Size() > 0) {
                out.Append(",\n      \"quads\": [");
                for (int i = 0; i < quads.Size(); i++) {
                    RectF q = quads.at(i);
                    if (i) {
                        out.Append(", ");
                    }
                    out.AppendFmt("%.3f, %.3f, %.3f, %.3f", q.x, q.y, q.dx, q.dy);
                }
                out.AppendChar(']');
            }
        }
        if (annot->type == AnnotationType::PolyLine) {
            Vec<PointF> pts;
            GetPolyLineVertices(annot, pts);
            if (pts.Size() >= 2) {
                out.Append(",\n      \"vertices\": [");
                for (int i = 0; i < pts.Size(); i++) {
                    if (i) {
                        out.Append(", ");
                    }
                    PointF pt = pts.at(i);
                    out.AppendFmt("%.3f, %.3f", pt.x, pt.y);
                }
                out.AppendChar(']');
            }
        }
        if (annot->type == AnnotationType::Ink) {
            Vec<PointF> pts;
            Vec<int> counts;
            GetInkStrokes(annot, pts, counts);
            if (counts.Size() > 0) {
                out.Append(",\n      \"ink\": [");
                int at = 0;
                for (int i = 0; i < counts.Size(); i++) {
                    if (i) {
                        out.Append(", ");
                    }
                    out.AppendChar('[');
                    int n = counts.at(i);
                    for (int k = 0; k < n; k++) {
                        if (k) {
                            out.Append(", ");
                        }
                        PointF pt = pts.at(at++);
                        out.AppendFmt("%.3f, %.3f", pt.x, pt.y);
                    }
                    out.AppendChar(']');
                }
                out.AppendChar(']');
            }
        }
        const char* author = Author(annot);
        if (!str::IsEmpty(author)) {
            out.Append(",\n      \"author\": ");
            AppendJsonString(out, author);
        }
        TempStr contents = Contents(annot);
        if (!str::IsEmpty(contents)) {
            out.Append(",\n      \"contents\": ");
            AppendJsonString(out, contents);
        }
        time_t modified = ModificationDate(annot);
        if (modified > 0) {
            out.AppendFmt(",\n      \"modified\": %lld", (long long)modified);
        }
        out.Append("\n    }");
    }
    if (any) {
        out.AppendChar('\n');
    }
    out.Append("  ]\n}\n");
    if (!any) {
        return nullptr;
    }
    return out.StealData();
}

static TempStr ExchangePathTemp(WindowTab* tab) {
    TempStr base = path::GetBaseNameTemp(path::GetPathNoExtTemp(tab->filePath));
    return path::JoinTemp(path::GetDirTemp(tab->filePath), str::JoinTemp(base, "-annotations.json"));
}

static bool ExportJson(WindowTab* tab, HWND parent, char* json) {
    if (!json) {
        Note(parent, _TRA("No annotations to export."));
        return false;
    }
    bool ok = SaveDataToFile(parent, ExchangePathTemp(tab), ByteSlice((const u8*)json, str::Len(json)));
    str::Free(json);
    if (ok) {
        Note(parent, _TRA("Exported annotations."));
    }
    return ok;
}

struct PdfInkSample {
    int stroke = 0;
    int coord = 0;
    float value = 0;
};

struct PdfMark {
    AnnotationType type = AnnotationType::Unknown;
    bool outline = false;
    int page = 0;
    RectF rect{};
    bool hasRect = false;
    PdfColor color = 0;
    bool hasColor = false;
    PdfColor background = 0;
    bool hasBackground = false;
    PdfColor borderColor = 0;
    bool hasBorderColor = false;
    PdfColor interior = 0;
    bool hasInterior = false;
    int opacity = 255;
    bool hasOpacity = false;
    float border = 0;
    bool hasBorder = false;
    int textSize = 0;
    int align = 0;
    bool hasAlign = false;
    int lineStart = 0;
    int lineEnd = 0;
    bool hasLineEnds = false;
    bool hasLine = false;
    PointF lineA{};
    PointF lineB{};
    time_t modified = 0;
    char* author = nullptr;
    char* contents = nullptr;
    char* icon = nullptr;
    char* font = nullptr;
    Vec<float> rectParts;
    Vec<float> lineParts;
    Vec<float> quadParts;
    Vec<RectF> quads;
    Vec<PdfInkSample> inkSamples;
    Vec<float> vertexParts;
    Vec<PointF> inkPoints;
    Vec<int> inkCounts;

    ~PdfMark() {
        str::Free(author);
        str::Free(contents);
        str::Free(icon);
        str::Free(font);
    }
};

static AnnotationType TypeFromName(const char* name, bool* outline) {
    *outline = false;
    if (str::EqI(name, "underline")) {
        return AnnotationType::Underline;
    }
    if (str::EqI(name, "squiggly")) {
        return AnnotationType::Squiggly;
    }
    if (str::EqI(name, "strikeout") || str::EqI(name, "strikeOut")) {
        return AnnotationType::StrikeOut;
    }
    if (str::EqI(name, "text")) {
        return AnnotationType::Text;
    }
    if (str::EqI(name, "freeText") || str::EqI(name, "freetext")) {
        return AnnotationType::FreeText;
    }
    if (str::EqI(name, "stamp")) {
        return AnnotationType::Stamp;
    }
    if (str::EqI(name, "caret")) {
        return AnnotationType::Caret;
    }
    if (str::EqI(name, "line")) {
        return AnnotationType::Line;
    }
    if (str::EqI(name, "squareOutline")) {
        *outline = true;
        return AnnotationType::Square;
    }
    if (str::EqI(name, "square")) {
        return AnnotationType::Square;
    }
    if (str::EqI(name, "circle")) {
        return AnnotationType::Circle;
    }
    if (str::EqI(name, "ink")) {
        return AnnotationType::Ink;
    }
    if (str::EqI(name, "polyLine") || str::EqI(name, "polyline")) {
        return AnnotationType::PolyLine;
    }
    if (str::EqI(name, "highlight")) {
        return AnnotationType::Highlight;
    }
    return AnnotationType::Unknown;
}

static bool ParseBracket(const char* s, int* idx, const char** rest) {
    if (!s || *s != '[') {
        return false;
    }
    s++;
    if (!str::IsDigit(*s)) {
        return false;
    }
    int n = 0;
    while (str::IsDigit(*s)) {
        n = n * 10 + (*s - '0');
        s++;
    }
    if (*s != ']') {
        return false;
    }
    *idx = n;
    *rest = s + 1;
    return true;
}

static bool SplitAnnotPath(const char* path, int* idx, const char** prop) {
    const char* prefix = "/annotations[";
    if (!str::StartsWith(path, prefix)) {
        return false;
    }
    const char* rest = nullptr;
    if (!ParseBracket(path + str::Len(prefix) - 1, idx, &rest) || !rest || *rest != '/') {
        return false;
    }
    *prop = rest + 1;
    return true;
}

static void SetFloatAt(Vec<float>& values, int idx, float value) {
    if (idx < 0 || idx > 20000) {
        return;
    }
    while (values.Size() <= idx) {
        values.Append(0);
    }
    values.at(idx) = value;
}

static PdfMark* EnsurePdfMark(Vec<PdfMark*>& items, int idx) {
    if (idx < 0 || idx > 100000) {
        return nullptr;
    }
    while (items.Size() <= idx) {
        items.Append(new PdfMark());
    }
    return items.at(idx);
}

struct PdfExchangeVisitor : json::ValueVisitor {
    Vec<PdfMark*> items;
    char* format = nullptr;
    char* kind = nullptr;

    ~PdfExchangeVisitor() {
        str::Free(format);
        str::Free(kind);
        DeleteVecMembers(items);
    }

    bool Visit(const char* path, const char* value, json::Type type) override {
        if (str::Eq(path, "/format") && type == json::Type::String) {
            str::ReplaceWithCopy(&format, value);
            return true;
        }
        if (str::Eq(path, "/kind") && type == json::Type::String) {
            str::ReplaceWithCopy(&kind, value);
            return true;
        }
        int idx = -1;
        const char* prop = nullptr;
        if (!SplitAnnotPath(path, &idx, &prop)) {
            return true;
        }
        PdfMark* mark = EnsurePdfMark(items, idx);
        if (!mark) {
            return false;
        }
        if (type == json::Type::String) {
            if (str::Eq(prop, "type")) {
                mark->type = TypeFromName(value, &mark->outline);
            } else if (str::Eq(prop, "author")) {
                str::ReplaceWithCopy(&mark->author, value);
            } else if (str::Eq(prop, "contents")) {
                str::ReplaceWithCopy(&mark->contents, value);
            } else if (str::Eq(prop, "icon")) {
                str::ReplaceWithCopy(&mark->icon, value);
            } else if (str::Eq(prop, "font")) {
                str::ReplaceWithCopy(&mark->font, value);
            }
            return true;
        }
        if (type != json::Type::Number) {
            return true;
        }
        if (str::Eq(prop, "page")) {
            str::Parse(value, "%d", &mark->page);
        } else if (str::Eq(prop, "color")) {
            uint color = 0;
            str::Parse(value, "%u", &color);
            mark->color = color;
            mark->hasColor = color != 0;
        } else if (str::Eq(prop, "background")) {
            uint color = 0;
            str::Parse(value, "%u", &color);
            mark->background = color;
            mark->hasBackground = color != 0;
        } else if (str::Eq(prop, "borderColor")) {
            uint color = 0;
            str::Parse(value, "%u", &color);
            mark->borderColor = color;
            mark->hasBorderColor = true;
        } else if (str::Eq(prop, "interior")) {
            uint color = 0;
            str::Parse(value, "%u", &color);
            mark->interior = color;
            mark->hasInterior = color != 0;
        } else if (str::Eq(prop, "opacity")) {
            str::Parse(value, "%d", &mark->opacity);
            mark->hasOpacity = true;
        } else if (str::Eq(prop, "border")) {
            str::Parse(value, "%f", &mark->border);
            mark->hasBorder = true;
        } else if (str::Eq(prop, "textSize")) {
            str::Parse(value, "%d", &mark->textSize);
        } else if (str::Eq(prop, "align")) {
            str::Parse(value, "%d", &mark->align);
            mark->hasAlign = true;
        } else if (str::Eq(prop, "lineStart")) {
            str::Parse(value, "%d", &mark->lineStart);
            mark->hasLineEnds = true;
        } else if (str::Eq(prop, "lineEnd")) {
            str::Parse(value, "%d", &mark->lineEnd);
            mark->hasLineEnds = true;
        } else if (str::Eq(prop, "modified")) {
            i64 secs = 0;
            str::Parse(value, "%lld", &secs);
            mark->modified = (time_t)secs;
        } else if (str::StartsWith(prop, "rect[")) {
            int coord = 0;
            const char* rest = nullptr;
            float n = 0;
            if (ParseBracket(prop + 4, &coord, &rest) && str::Parse(value, "%f", &n)) {
                SetFloatAt(mark->rectParts, coord, n);
            }
        } else if (str::StartsWith(prop, "line[")) {
            int coord = 0;
            const char* rest = nullptr;
            float n = 0;
            if (ParseBracket(prop + 4, &coord, &rest) && str::Parse(value, "%f", &n)) {
                SetFloatAt(mark->lineParts, coord, n);
            }
        } else if (str::StartsWith(prop, "quads[")) {
            int coord = 0;
            const char* rest = nullptr;
            float n = 0;
            if (ParseBracket(prop + 5, &coord, &rest) && str::Parse(value, "%f", &n)) {
                SetFloatAt(mark->quadParts, coord, n);
            }
        } else if (str::StartsWith(prop, "vertices[")) {
            int coord = 0;
            const char* rest = nullptr;
            float n = 0;
            if (ParseBracket(prop + 8, &coord, &rest) && str::Parse(value, "%f", &n)) {
                SetFloatAt(mark->vertexParts, coord, n);
            }
        } else if (str::StartsWith(prop, "ink[")) {
            int stroke = 0;
            int coord = 0;
            const char* rest = nullptr;
            float n = 0;
            if (ParseBracket(prop + 3, &stroke, &rest) && ParseBracket(rest, &coord, &rest) &&
                str::Parse(value, "%f", &n) && stroke >= 0 && stroke < 10000 && coord >= 0 && coord < 20000) {
                PdfInkSample sample;
                sample.stroke = stroke;
                sample.coord = coord;
                sample.value = n;
                mark->inkSamples.Append(sample);
            }
        }
        return true;
    }
};

static void FinishPdfMark(PdfMark* mark) {
    if (mark->rectParts.Size() >= 4) {
        mark->rect = RectF(mark->rectParts.at(0), mark->rectParts.at(1), mark->rectParts.at(2), mark->rectParts.at(3));
        mark->hasRect = mark->rect.dx >= 0.5f && mark->rect.dy >= 0.5f;
    }
    if (mark->lineParts.Size() >= 4) {
        mark->lineA = PointF(mark->lineParts.at(0), mark->lineParts.at(1));
        mark->lineB = PointF(mark->lineParts.at(2), mark->lineParts.at(3));
        mark->hasLine = true;
    }
    for (int i = 0; i + 3 < mark->quadParts.Size(); i += 4) {
        RectF q(mark->quadParts.at(i), mark->quadParts.at(i + 1), mark->quadParts.at(i + 2), mark->quadParts.at(i + 3));
        if (q.dx >= 0.2f && q.dy >= 0.2f) {
            mark->quads.Append(q);
        }
    }
    if (mark->type == AnnotationType::PolyLine && mark->vertexParts.Size() >= 4 &&
        (mark->vertexParts.Size() % 2) == 0) {
        for (int i = 0; i + 1 < mark->vertexParts.Size(); i += 2) {
            mark->inkPoints.Append(PointF(mark->vertexParts.at(i), mark->vertexParts.at(i + 1)));
        }
        mark->inkCounts.Append(mark->inkPoints.Size());
    }
    int strokes = 0;
    for (PdfInkSample& sample : mark->inkSamples) {
        if (sample.stroke + 1 > strokes) {
            strokes = sample.stroke + 1;
        }
    }
    for (int stroke = 0; stroke < strokes; stroke++) {
        int coords = 0;
        for (PdfInkSample& sample : mark->inkSamples) {
            if (sample.stroke == stroke && sample.coord + 1 > coords) {
                coords = sample.coord + 1;
            }
        }
        if (coords < 4 || (coords % 2) != 0) {
            continue;
        }
        int nPoints = coords / 2;
        for (int p = 0; p < nPoints; p++) {
            float x = 0;
            float y = 0;
            for (PdfInkSample& sample : mark->inkSamples) {
                if (sample.stroke != stroke) {
                    continue;
                }
                if (sample.coord == p * 2) {
                    x = sample.value;
                } else if (sample.coord == p * 2 + 1) {
                    y = sample.value;
                }
            }
            mark->inkPoints.Append(PointF(x, y));
        }
        mark->inkCounts.Append(nPoints);
    }
}

static bool Near(float a, float b) {
    float d = a - b;
    return d < 2.f && d > -2.f;
}

static bool RectNear(RectF a, RectF b) {
    return Near(a.x, b.x) && Near(a.y, b.y) && Near(a.dx, b.dx) && Near(a.dy, b.dy);
}

static bool SameText(const char* a, const char* b) {
    if (!a) {
        a = "";
    }
    if (!b) {
        b = "";
    }
    return str::Eq(a, b);
}

static bool PdfMarksMatch(Annotation* annot, PdfMark* mark) {
    bool outline = IsPdfRectangleOutline(annot);
    if (annot->pageNo != mark->page || annot->type != mark->type || outline != mark->outline) {
        return false;
    }
    if (!SameText(Author(annot), mark->author) || !SameText(Contents(annot), mark->contents)) {
        return false;
    }
    if (mark->type == AnnotationType::Line && mark->hasLine) {
        PointF a{}, b{};
        if (!GetLinePoints(annot, a, b)) {
            return false;
        }
        return Near(a.x, mark->lineA.x) && Near(a.y, mark->lineA.y) && Near(b.x, mark->lineB.x) &&
               Near(b.y, mark->lineB.y);
    }
    if (mark->type == AnnotationType::Ink || mark->type == AnnotationType::PolyLine) {
        Vec<PointF> pts;
        Vec<int> counts;
        if (mark->type == AnnotationType::PolyLine) {
            GetPolyLineVertices(annot, pts);
        } else {
            GetInkStrokes(annot, pts, counts);
        }
        if (pts.Size() != mark->inkPoints.Size()) {
            return false;
        }
        int n = pts.Size();
        int step = n > 8 ? n / 8 : 1;
        for (int i = 0; i < n; i += step) {
            if (!Near(pts.at(i).x, mark->inkPoints.at(i).x) || !Near(pts.at(i).y, mark->inkPoints.at(i).y)) {
                return false;
            }
        }
        return true;
    }
    if (mark->quads.Size() > 0) {
        Vec<RectF> quads = GetQuadPointsAsRect(annot);
        if (quads.Size() != mark->quads.Size()) {
            return false;
        }
        for (int i = 0; i < quads.Size(); i++) {
            if (!RectNear(quads.at(i), mark->quads.at(i))) {
                return false;
            }
        }
        return true;
    }
    return mark->hasRect && RectNear(GetRect(annot), mark->rect);
}

static void FillParsed(ParsedColor& parsed, PdfColor color) {
    parsed = {};
    if (!color) {
        return;
    }
    parsed.wasParsed = true;
    parsed.parsedOk = true;
    parsed.pdfCol = color;
    u8 r, g, b, a;
    UnpackPdfColor(color, r, g, b, a);
    parsed.col = MkColor(r, g, b);
}

static Annotation* CreatePdfMark(EngineBase* engine, PdfMark* mark) {
    AnnotCreateArgs args;
    args.annotType = mark->outline ? AnnotationType::SquareOutline : mark->type;
    if (mark->type == AnnotationType::FreeText) {
        FillParsed(args.col, mark->hasColor ? mark->color : 0);
        FillParsed(args.bgCol, mark->hasBackground ? mark->background : 0);
        if (mark->textSize > 0) {
            args.textSize = mark->textSize;
        }
        if (mark->hasBorder) {
            args.borderWidth = (int)(mark->border + 0.5f);
        }
        if (mark->hasOpacity) {
            args.opacity = std::clamp((mark->opacity * 100 + 127) / 255, 0, 100);
        }
        args.content = mark->contents;
    } else if (mark->hasColor) {
        FillParsed(args.col, mark->color);
    }
    if (mark->type == AnnotationType::Ink) {
        if (mark->inkCounts.Size() < 1) {
            return nullptr;
        }
        return EngineMupdfCreateAnnotationInkStrokes(engine, mark->page, mark->inkPoints.LendData(),
                                                     mark->inkCounts.LendData(), mark->inkCounts.Size(), &args, -1.f);
    }
    if (mark->type == AnnotationType::PolyLine) {
        if (mark->inkPoints.Size() < 2) {
            return nullptr;
        }
        return EngineMupdfCreateAnnotationPolyLine(engine, mark->page, mark->inkPoints.LendData(),
                                                   mark->inkPoints.Size(), &args);
    }
    PointF pos{mark->hasRect ? mark->rect.x : 72.f, mark->hasRect ? mark->rect.y : 72.f};
    Annotation* annot = EngineMupdfCreateAnnotation(engine, mark->page, pos, &args);
    if (!annot) {
        return nullptr;
    }
    if (mark->type == AnnotationType::Line && mark->hasLine) {
        SetLine(annot, mark->lineA, mark->lineB);
    } else if (mark->quads.Size() > 0) {
        SetQuadPointsAsRect(annot, mark->quads, false);
    } else if (mark->hasRect && mark->type != AnnotationType::Ink) {
        SetRect(annot, mark->rect, true);
    }
    return annot;
}

static void ApplyPdfMarkStyle(Annotation* annot, PdfMark* mark) {
    if (mark->type != AnnotationType::FreeText && mark->hasColor) {
        SetColor(annot, mark->color);
    }
    if (mark->hasOpacity) {
        SetOpacity(annot, std::clamp(mark->opacity, 0, 255));
    }
    if (mark->hasBorder && (mark->type == AnnotationType::FreeText || mark->type == AnnotationType::Line ||
                            mark->type == AnnotationType::Square || mark->type == AnnotationType::Circle ||
                            mark->type == AnnotationType::Ink || mark->type == AnnotationType::PolyLine)) {
        SetBorderWidthFloat(annot, mark->border);
    }
    if (mark->type == AnnotationType::FreeText) {
        if (!str::IsEmpty(mark->font)) {
            SetDefaultAppearanceTextFont(annot, mark->font);
        }
        if (mark->textSize > 0) {
            SetDefaultAppearanceTextSize(annot, mark->textSize);
        }
        if (mark->hasColor) {
            SetDefaultAppearanceTextColor(annot, mark->color);
        }
        if (mark->hasAlign && mark->align >= 0 && mark->align <= 2) {
            SetQuadding(annot, mark->align);
        }
        if (mark->hasBorderColor) {
            SetFreeTextBorderColor(annot, mark->borderColor);
        }
    }
    if (mark->hasInterior && !mark->outline &&
        (mark->type == AnnotationType::Line || mark->type == AnnotationType::Square ||
         mark->type == AnnotationType::Circle)) {
        SetInteriorColor(annot, mark->interior);
    }
    if (mark->type == AnnotationType::Line && mark->hasLineEnds) {
        if (mark->lineStart >= 0 && mark->lineStart <= 9) {
            SetLineStartStyles(annot, mark->lineStart);
        }
        if (mark->lineEnd >= 0 && mark->lineEnd <= 9) {
            SetLineEndStyles(annot, mark->lineEnd);
        }
    }
    if ((mark->type == AnnotationType::Text || mark->type == AnnotationType::Stamp) && !str::IsEmpty(mark->icon)) {
        SetIconName(annot, mark->icon);
    }
    if (mark->contents) {
        SetContents(annot, mark->contents);
    }
    if (AnnotationHasAuthor(annot)) {
        SetAuthor(annot, mark->author ? mark->author : "");
    }
    SetModificationDate(annot, mark->modified);
}

static void ReportMerge(HWND parent, int added, int skipped) {
    if (added > 0 && skipped > 0) {
        Note(parent, str::FormatTemp(_TRA("Added %d annotations. %d were already in this document."), added, skipped));
        return;
    }
    if (added > 0) {
        Note(parent, str::FormatTemp(_TRA("Added %d annotations."), added));
        return;
    }
    if (skipped > 0) {
        Note(parent, _TRA("Those annotations are already in this document."));
        return;
    }
    Note(parent, _TRA("No annotations were added."));
}

static bool MergePdf(WindowTab* tab, HWND parent, const char* json) {
    EngineBase* engine = tab->GetEngine();
    if (!engine) {
        return false;
    }
    PdfExchangeVisitor visitor;
    if (!json::Parse(json, &visitor)) {
        Warn(parent, _TRA("Could not read the annotation file."));
        return false;
    }
    Vec<Annotation*> existing;
    EngineMupdfGetAnnotations(engine, existing);
    int pageCount = engine->PageCount();
    int added = 0;
    int skipped = 0;
    for (PdfMark* mark : visitor.items) {
        if (!mark) {
            continue;
        }
        FinishPdfMark(mark);
        if (mark->type == AnnotationType::Unknown || mark->page < 1 || mark->page > pageCount) {
            continue;
        }
        if (mark->type == AnnotationType::Stamp && str::IsEmpty(mark->icon)) {
            continue;
        }
        bool exists = false;
        for (Annotation* annot : existing) {
            if (annot && PdfMarksMatch(annot, mark)) {
                exists = true;
                break;
            }
        }
        if (exists) {
            skipped++;
            continue;
        }
        Annotation* created = CreatePdfMark(engine, mark);
        if (!created) {
            logf("MergePdf: could not recreate page %d\n", mark->page);
            continue;
        }
        ApplyPdfMarkStyle(created, mark);
        existing.Append(created);
        added++;
    }
    if (added > 0) {
        if (tab->editAnnotsWindow) {
            UpdateAnnotationsList(tab->editAnnotsWindow);
        }
        if (tab->win) {
            MainWindowRerender(tab->win);
        }
    }
    ReportMerge(parent, added, skipped);
    return added > 0;
}

struct ExchangeSniff : json::ValueVisitor {
    char* format = nullptr;
    char* kind = nullptr;
    bool page = false;
    bool chapter = false;

    ~ExchangeSniff() {
        str::Free(format);
        str::Free(kind);
    }

    bool Visit(const char* path, const char* value, json::Type type) override {
        if (str::Eq(path, "/format") && type == json::Type::String) {
            str::ReplaceWithCopy(&format, value);
        } else if (str::Eq(path, "/kind") && type == json::Type::String) {
            str::ReplaceWithCopy(&kind, value);
        } else if (type == json::Type::Number && str::EndsWith(path, "/page")) {
            page = true;
        } else if (type == json::Type::Number && str::EndsWith(path, "/chapter")) {
            chapter = true;
        }
        return true;
    }
};

static const char* SniffKind(ExchangeSniff& sniff) {
    if (sniff.format && !str::Eq(sniff.format, "sumatrapdf-annotations")) {
        return nullptr;
    }
    if (sniff.kind && str::EqI(sniff.kind, "pdf")) {
        return "pdf";
    }
    if (sniff.kind && str::EqI(sniff.kind, "ebook")) {
        return "ebook";
    }
    if (!sniff.kind && sniff.page && !sniff.chapter) {
        return "pdf";
    }
    if (!sniff.kind && sniff.chapter && !sniff.page) {
        return "ebook";
    }
    return nullptr;
}

static char* PickExchangeFile(HWND parent) {
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = parent;
    ofn.lpstrFilter = L"JSON (*.json)\0*.json\0\0";
    ofn.nFilterIndex = 1;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_EXPLORER;
    ofn.lpstrTitle = ToWStrTemp(_TRA("Merge…"));
    WCHAR file[MAX_PATH * 4] = {};
    ofn.lpstrFile = file;
    ofn.nMaxFile = dimof(file);
    if (!AppGetOpenFileNameW(&ofn)) {
        return nullptr;
    }
    return str::Dup(ToUtf8Temp(file));
}

bool AnnotationExchangeExport(WindowTab* tab, HWND parent) {
    if (!tab) {
        return false;
    }
    char* json = nullptr;
    if (PdfTab(tab)) {
        json = BuildPdfExchange(tab);
    } else if (EbookAnnotationsSupported(tab)) {
        json = EbookAnnotationsBuildExchange(tab);
    } else {
        return false;
    }
    return ExportJson(tab, parent, json);
}

bool AnnotationExchangeMerge(WindowTab* tab, HWND parent) {
    if (!tab || (!PdfTab(tab) && !EbookAnnotationsSupported(tab))) {
        return false;
    }
    AutoFreeStr path(PickExchangeFile(parent));
    if (!path) {
        return false;
    }
    ByteSlice data = file::ReadFile(path);
    if (data.empty()) {
        Warn(parent, _TRA("Could not read the annotation file."));
        return false;
    }
    defer {
        data.Free();
    };
    const char* json = (const char*)data.data();
    ExchangeSniff sniff;
    if (!json::Parse(json, &sniff)) {
        Warn(parent, _TRA("Could not read the annotation file."));
        return false;
    }
    const char* kind = SniffKind(sniff);
    bool pdf = PdfTab(tab);
    if (!kind || (pdf && !str::Eq(kind, "pdf")) || (!pdf && !str::Eq(kind, "ebook"))) {
        Warn(parent, kind ? _TRA("This file is for a different kind of document.")
                          : _TRA("This file is not an annotation exchange file."));
        return false;
    }
    if (pdf) {
        return MergePdf(tab, parent, json);
    }
    int skipped = 0;
    int added = EbookAnnotationsMergeExchange(tab, json, &skipped);
    if (added < 0) {
        Warn(parent, added == -2 ? _TRA("This file is for a different kind of document.")
                                 : _TRA("Could not read the annotation file."));
        return false;
    }
    if (added > 0) {
        EbookAnnotationsInvalidateLayoutCaches(tab);
        if (tab->editEbookAnnotsWindow) {
            UpdateEbookAnnotationsList(tab->editEbookAnnotsWindow, nullptr);
        }
        if (tab->win) {
            RefreshAnnotationOverlay(tab->win);
        }
    }
    ReportMerge(parent, added, skipped);
    return added > 0;
}
