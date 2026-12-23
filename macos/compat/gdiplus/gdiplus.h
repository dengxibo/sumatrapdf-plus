#pragma once

#include <stdint.h>
#include <stddef.h>

namespace Gdiplus {

struct PrivateFontCollection;

typedef uint32_t ARGB;
typedef int PixelFormat;

enum Status {
    Ok = 0,
    GenericError = -1,
    InvalidParameter = -2,
    OutOfMemory = -3,
    ObjectBusy = -4,
    InsufficientBuffer = -5,
    NotImplemented = -6,
    Win32Error = -7,
    WrongState = -8,
    Aborted = -9,
    FileNotFound = -10,
    ValueOverflow = -11,
    AccessDenied = -12,
    UnknownImageFormat = -13,
    FontFamilyNotFound = -14,
    FontStyleNotFound = -15,
    NotTrueTypeFont = -16,
    UnsupportedGdiplusVersion = -17,
    GdiplusNotInitialized = -18,
    PropertyNotFound = -19,
    PropertyNotSupported = -20,
};

enum Unit {
    UnitWorld = 0,
    UnitDisplay = 1,
    UnitPixel = 2,
    UnitPoint = 3,
    UnitInch = 4,
    UnitDocument = 5,
    UnitMillimeter = 6,
};

enum FontStyle {
    FontStyleRegular = 0,
    FontStyleBold = 1,
    FontStyleItalic = 2,
    FontStyleBoldItalic = 3,
    FontStyleUnderline = 4,
    FontStyleStrikeout = 8,
};

enum TextRenderingHint {
    TextRenderingHintSystemDefault = 0,
    TextRenderingHintSingleBitPerPixelGridFit = 1,
    TextRenderingHintSingleBitPerPixel = 2,
    TextRenderingHintAntiAliasGridFit = 3,
    TextRenderingHintAntiAlias = 4,
    TextRenderingHintClearTypeGridFit = 5,
};

enum DashStyle {
    DashStyleSolid = 0,
    DashStyleDash = 1,
    DashStyleDot = 2,
    DashStyleDashDot = 3,
    DashStyleDashDotDot = 4,
    DashStyleCustom = 5,
};

enum MatrixOrder {
    MatrixOrderPrepend = 0,
    MatrixOrderAppend = 1,
};

enum LineCap {
    LineCapFlat = 0,
    LineCapSquare = 1,
    LineCapRound = 2,
    LineCapTriangle = 3,
};

enum StringAlignment {
    StringAlignmentNear = 0,
    StringAlignmentCenter = 1,
    StringAlignmentFar = 2,
};

enum StringFormatFlags {
    StringFormatFlagsDirectionRightToLeft = 0x00000001,
    StringFormatFlagsDirectionVertical = 0x00000002,
    StringFormatFlagsNoFitBlackBox = 0x00000004,
    StringFormatFlagsDisplayFormatControl = 0x00000020,
    StringFormatFlagsNoFontFallback = 0x00000400,
    StringFormatFlagsMeasureTrailingSpaces = 0x00000800,
    StringFormatFlagsNoWrap = 0x00001000,
    StringFormatFlagsLineLimit = 0x00002000,
    StringFormatFlagsNoClip = 0x00004000,
};

enum ImageLockMode {
    ImageLockModeRead = 1,
    ImageLockModeWrite = 2,
    ImageLockModeUserInputBuf = 4,
};

typedef int PixelFormat;
const PixelFormat PixelFormat32bppARGB = 0x26200A;
const PixelFormat PixelFormat32bppPARGB = 0xE200B;
const PixelFormat PixelFormat32bppRGB = 0x22009;
const PixelFormat PixelFormat24bppRGB = 0x21808;
const PixelFormat PixelFormat8bppIndexed = 0x30803;
const PixelFormat PixelFormatGDI = 0x00020000;
const PixelFormat PixelFormatUndefined = 0;

struct Color {
    ARGB value = 0;

    Color() = default;
    Color(ARGB argb) : value(argb) {}
    Color(uint8_t r, uint8_t g, uint8_t b) : value((ARGB)0xFF000000 | ((ARGB)r << 16) | ((ARGB)g << 8) | (ARGB)b) {}
    Color(int a, uint8_t r, uint8_t g, uint8_t b)
        : value(((ARGB)(a & 0xFF) << 24) | ((ARGB)r << 16) | ((ARGB)g << 8) | (ARGB)b) {}
    Color(uint8_t a, uint8_t r, uint8_t g, uint8_t b)
        : value(((ARGB)a << 24) | ((ARGB)r << 16) | ((ARGB)g << 8) | (ARGB)b) {}

    void SetValue(ARGB v) { value = v; }
    ARGB GetValue() const { return value; }
    operator ARGB() const { return value; }
    static const Color White;
    static const Color Black;
    static const Color Red;
    static const Color Green;
    static const Color Blue;
    static const Color Transparent;
    uint8_t GetA() const { return (uint8_t)(value >> 24); }
    uint8_t GetR() const { return (uint8_t)(value >> 16); }
    uint8_t GetG() const { return (uint8_t)(value >> 8); }
    uint8_t GetB() const { return (uint8_t)value; }
    bool operator==(const Color& o) const { return value == o.value; }
    bool operator!=(const Color& o) const { return value != o.value; }
};

inline const Color Color::White((ARGB)0xFFFFFFFF);
inline const Color Color::Black((ARGB)0xFF000000);
inline const Color Color::Red((ARGB)0xFFFF0000);
inline const Color Color::Green((ARGB)0xFF00FF00);
inline const Color Color::Blue((ARGB)0xFF0000FF);
inline const Color Color::Transparent((ARGB)0x00000000);

struct Point {
    int X = 0;
    int Y = 0;
    Point() = default;
    Point(int x_, int y_) : X(x_), Y(y_) {}
};

struct PointF {
    float X = 0;
    float Y = 0;
    PointF() = default;
    PointF(float x_, float y_) : X(x_), Y(y_) {}
};

struct Size {
    int Width = 0;
    int Height = 0;
    Size() = default;
    Size(int w, int h) : Width(w), Height(h) {}
};

struct SizeF {
    float Width = 0;
    float Height = 0;
    SizeF() = default;
    SizeF(float w, float h) : Width(w), Height(h) {}
};

struct Rect {
    int X = 0;
    int Y = 0;
    int Width = 0;
    int Height = 0;
    Rect() = default;
    Rect(int x_, int y_, int w_, int h_) : X(x_), Y(y_), Width(w_), Height(h_) {}
    int GetLeft() const { return X; }
    int GetTop() const { return Y; }
    int GetRight() const { return X + Width; }
    int GetBottom() const { return Y + Height; }
    void Inflate(int dx, int dy) {
        X -= dx;
        Y -= dy;
        Width += dx * 2;
        Height += dy * 2;
    }
};

struct RectF {
    float X = 0;
    float Y = 0;
    float Width = 0;
    float Height = 0;
    RectF() = default;
    RectF(float x_, float y_, float w_, float h_) : X(x_), Y(y_), Width(w_), Height(h_) {}
    float GetLeft() const { return X; }
    float GetTop() const { return Y; }
    float GetRight() const { return X + Width; }
    float GetBottom() const { return Y + Height; }
    void Inflate(float dx, float dy) {
        X -= dx;
        Y -= dy;
        Width += dx * 2;
        Height += dy * 2;
    }
};

struct Matrix {
    float m[6] = {1, 0, 0, 1, 0, 0};
    Matrix() = default;
    Matrix(float m11, float m12, float m21, float m22, float dx, float dy) {
        m[0] = m11;
        m[1] = m12;
        m[2] = m21;
        m[3] = m22;
        m[4] = dx;
        m[5] = dy;
    }
    Status Translate(float dx, float dy);
    Status Translate(float dx, float dy, MatrixOrder order);
    Status Scale(float sx, float sy);
    Status Scale(float sx, float sy, MatrixOrder order);
    Status Rotate(float degrees);
    Status Rotate(float degrees, MatrixOrder order);
    Status Reset() {
        m[0] = 1;
        m[1] = 0;
        m[2] = 0;
        m[3] = 1;
        m[4] = 0;
        m[5] = 0;
        return Ok;
    }
    Status Invert();
    Status Multiply(const Matrix* other, int order = 0);
    Status TransformPoints(PointF* pts, int count) const;
    Status TransformPoints(Point* pts, int count) const;
};

struct Brush {
    Color color;
    virtual ~Brush() = default;
    virtual Status GetLastStatus() const { return Ok; }
};

struct SolidBrush : Brush {
    explicit SolidBrush(const Color& c) { color = c; }
};

struct Pen {
    Color color;
    float width = 1.f;
    DashStyle dashStyle = DashStyleSolid;
    Status lastStatus = Ok;
    Pen() = default;
    Pen(const Color& c, float w = 1.f) : color(c), width(w) {}
    Status SetDashStyle(DashStyle style) {
        dashStyle = style;
        return Ok;
    }
    Status SetColor(const Color& c) {
        color = c;
        return Ok;
    }
    Status SetWidth(float w) {
        width = w;
        return Ok;
    }
    Status GetLastStatus() const { return lastStatus; }
};

struct FontFamily {
    const WCHAR* name = nullptr;
    FontFamily() = default;
    FontFamily(const WCHAR* name_) : name(name_) {}
};

struct Font {
    const WCHAR* name = nullptr;
    float size = 12.f;
    int style = 0;
    Unit unit = UnitPoint;
    Status lastStatus = Ok;
    Font() = default;
    Font(const WCHAR* family, float emSize, int fontStyle = 0, Unit unit_ = UnitPoint)
        : name(family), size(emSize), style(fontStyle), unit(unit_) {}
    Font(const FontFamily* family, float emSize, int fontStyle = 0, Unit unit_ = UnitPoint)
        : name(family ? family->name : nullptr), size(emSize), style(fontStyle), unit(unit_) {}
    Status GetLastStatus() const { return lastStatus; }
    float GetSize() const { return size; }
    int GetStyle() const { return style; }
    Status GetFamily(FontFamily* out) const {
        if (out) out->name = name;
        return Ok;
    }
};

struct StringFormat {
    int flags = 0;
    Status lastStatus = Ok;
    StringFormat() = default;
    explicit StringFormat(int f) : flags(f) {}
    Status GetLastStatus() const { return lastStatus; }
};

struct ImageAttributes {
    Status lastStatus = Ok;
};

struct Bitmap;
struct Image;

struct Graphics {
    TextRenderingHint hint = TextRenderingHintSystemDefault;
    int contrast = 0;
    Status lastStatus = Ok;
    void* macImpl = nullptr;
    Graphics();
    explicit Graphics(void* hdc);
    ~Graphics();
    Status SetTextRenderingHint(TextRenderingHint h) {
        hint = h;
        return Ok;
    }
    Status SetTextContrast(int c) {
        contrast = c;
        return Ok;
    }
    Status SetSmoothingMode(int) { return Ok; }
    Status SetPixelOffsetMode(int) { return Ok; }
    Status SetInterpolationMode(int) { return Ok; }
    Status SetCompositingQuality(int) { return Ok; }
    Status GetLastStatus() const { return lastStatus; }
    float GetDpiX() const { return 96.f; }
    float GetDpiY() const { return 96.f; }
    void SetTransform(const Matrix* m);
    void GetTransform(Matrix* m) const;
    void TranslateTransform(float dx, float dy, int order = 0);
    void ScaleTransform(float sx, float sy, int order = 0);
    void RotateTransform(float degrees, int order = 0);
    void ResetTransform();
    Status MeasureString(const WCHAR* s, int len, const Font* font, const RectF& layout, RectF* out) const;
    Status MeasureString(const WCHAR* s, int len, const Font* font, const PointF& origin, RectF* out) const;
    Status DrawString(const WCHAR* s, int len, const Font* font, const PointF& origin, const Brush* brush) const;
    Status DrawString(const WCHAR* s, int len, const Font* font, const RectF& layout, const StringFormat* fmt,
                      const Brush* brush) const;
    Status DrawImage(Bitmap* image, const RectF& dest, float srcX, float srcY, float srcW, float srcH, Unit unit) const;
    Status DrawImage(Image* image, const Rect& dest) const;
    Status DrawImage(Image* image, const RectF& dest) const;
    Status DrawLine(const Pen* pen, float x1, float y1, float x2, float y2) const;
    Status DrawLine(const Pen* pen, const PointF& p1, const PointF& p2) const {
        return DrawLine(pen, p1.X, p1.Y, p2.X, p2.Y);
    }
    Status DrawLine(const Pen* pen, int x1, int y1, int x2, int y2) const {
        return DrawLine(pen, (float)x1, (float)y1, (float)x2, (float)y2);
    }
    Status DrawRectangle(const Pen* pen, const Rect& rect) const;
    Status DrawRectangle(const Pen* pen, const RectF& rect) const;
    Status DrawRectangle(const Pen* pen, int x, int y, int w, int h) const {
        return DrawRectangle(pen, Rect(x, y, w, h));
    }
    Status DrawRectangle(const Pen* pen, float x, float y, float w, float h) const {
        return DrawRectangle(pen, RectF(x, y, w, h));
    }
    Status FillRectangle(const Brush* brush, const Rect& rect) const;
    Status FillRectangle(const Brush* brush, const RectF& rect) const;
    Status FillRectangle(const Brush* brush, int x, int y, int w, int h) const {
        return FillRectangle(brush, Rect(x, y, w, h));
    }
    Status FillRectangle(const Brush* brush, float x, float y, float w, float h) const {
        return FillRectangle(brush, RectF(x, y, w, h));
    }
    Status FillPolygon(const Brush* brush, const PointF* points, int count) const;
    Status DrawPolygon(const Pen* pen, const PointF* points, int count) const;
    void* GetHDC() { return nullptr; }
    void ReleaseHDC(void*) {}
};

struct BitmapData {
    int Width = 0;
    int Height = 0;
    int Stride = 0;
    PixelFormat PixelFormat = 0;
    void* Scan0 = nullptr;
    uintptr_t Reserved = 0;
};

struct Image {
    int width = 0;
    int height = 0;
    Status lastStatus = Ok;
    Image() = default;
    Image(int w, int h) : width(w), height(h) {}
    Status GetLastStatus() const { return lastStatus; }
    int GetWidth() const { return width; }
    int GetHeight() const { return height; }
    Status GetSize(SizeF* out) const {
        if (out) *out = SizeF((float)width, (float)height);
        return Ok;
    }
    float GetHorizontalResolution() const { return 96.f; }
    float GetVerticalResolution() const { return 96.f; }
    Status SetResolution(float, float) { return Ok; }
    Status Save(const WCHAR* filename, const void* clsid, const void* encoderParams = nullptr) const;
};

struct Bitmap : Image {
    void* macBits = nullptr;
    int macStride = 0;
    int macFormat = 0;
    bool macOwnsBits = false;
    Bitmap();
    Bitmap(int w, int h, int format = PixelFormat32bppARGB);
    Bitmap(void* hbitmap, void* palette);
    ~Bitmap();
    Status LockBits(const Rect* rect, uint32_t flags, int format, BitmapData* data);
    Status UnlockBits(const BitmapData* data);
    Bitmap* Clone(int x, int y, int w, int h, int format) const;
    Status GetHBITMAP(const Color& background, void** out) const;
    Status GetHBITMAP(void* out) const;
};

struct PrivateFontCollection {
    Status AddMemoryFont(const void* memory, int length) {
        (void)memory;
        (void)length;
        return Ok;
    }
    int GetFamilyCount() const { return 0; }
    Status GetFamilies(int num, FontFamily* families) const {
        (void)families;
        return num == 0 ? Ok : Ok;
    }
};

struct GdiplusStartupInput {
    uint32_t GdiplusVersion = 1;
    void* DebugEventCallback = nullptr;
    int SuppressBackgroundThread = 0;
    int SuppressExternalCodecs = 0;
};

struct GdiplusStartupOutput {
    void (*NotificationHook)(uintptr_t*) = [](uintptr_t*) {};
    void (*NotificationUnhook)(uintptr_t) = [](uintptr_t) {};
};

Status GdiplusStartup(uintptr_t* token, const GdiplusStartupInput* input, GdiplusStartupOutput* output);
void GdiplusShutdown(uintptr_t token);

} // namespace Gdiplus

using Gdiplus::PixelFormat24bppRGB;
using Gdiplus::PixelFormat32bppARGB;
using Gdiplus::PixelFormat32bppPARGB;
using Gdiplus::PixelFormatGDI;
using Gdiplus::PixelFormatUndefined;
using Gdiplus::ImageLockModeRead;
using Gdiplus::ImageLockModeWrite;
using Gdiplus::ImageLockModeUserInputBuf;
