#include "coretext_shim.h"

#include <CommonCrypto/CommonDigest.h>
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>
#include <ImageIO/ImageIO.h>
#include <Security/Security.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

namespace {

struct ShimContext {
    CGContextRef ctx;
    int height;
};

struct PrivateFont {
    uint16_t family[64];
    int familyLen;
    CFDataRef cfData;
    CTFontDescriptorRef descriptor;
    PrivateFont* next;
};

struct FontCacheEntry {
    const uint16_t* family;
    int familyLen;
    float pixels;
    int bold;
    int italic;
    CTFontRef font;
    FontCacheEntry* next;
};

pthread_mutex_t gShimFontMutex = PTHREAD_MUTEX_INITIALIZER;
PrivateFont* gShimPrivateFonts = nullptr;
FontCacheEntry* gShimFontCache = nullptr;
CGColorSpaceRef gShimColorSpace = nullptr;

CGColorSpaceRef ShimColorSpace() {
    if (!gShimColorSpace) {
        gShimColorSpace = CGColorSpaceCreateDeviceRGB();
    }
    return gShimColorSpace;
}

const char16_t* ShimMapFamily(const char16_t* family) {
    if (!family || !family[0]) {
        return u"Helvetica";
    }
    static const struct {
        const char16_t* from;
        const char16_t* to;
    } map[] = {
        {u"Times New Roman", u"Times"},
        {u"TimesNewRomanPSMT", u"Times"},
        {u"ArialMT", u"Helvetica"},
        {u"Arial", u"Helvetica"},
        {u"Courier New", u"Courier"},
        {u"CourierNewPSMT", u"Courier"},
        {u"Consolas", u"Menlo"},
        {u"CourierNew", u"Courier"},
        {u"Segoe UI", u"Helvetica Neue"},
        {u"SegoeUI", u"Helvetica Neue"},
        {u"Microsoft YaHei", u"PingFang SC"},
        {u"Microsoft YaHei UI", u"PingFang SC"},
        {u"SimSun", u"Songti SC"},
        {u"NSimSun", u"Songti SC"},
        {u"SimHei", u"PingFang SC"},
        {u"KaiTi", u"Kaiti SC"},
        {u"FangSong", u"STFangsong"},
        {u"Source Han Serif SC", u"Songti SC"},
        {u"Source Han Sans SC", u"PingFang SC"},
        {u"Noto Serif SC", u"Songti SC"},
        {u"Noto Sans SC", u"PingFang SC"},
        {u"SourceSansPro", u"Helvetica Neue"},
        {u"Literata", u"Georgia"},
        {u"Calibri", u"Helvetica Neue"},
        {u"Cambria", u"Times"},
        {u"Malgun Gothic", u"Apple SD Gothic Neo"},
        {u"MS Gothic", u"Hiragino Sans"},
        {u"MS Mincho", u"Hiragino Mincho ProN"},
        {u"Yu Gothic", u"Hiragino Sans"},
        {u"Microsoft JhengHei", u"PingFang TC"},
        {u"MingLiU", u"Songti TC"},
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        const char16_t* a = family;
        const char16_t* b = map[i].from;
        bool eq = true;
        while (*a && *b) {
            char16_t ca = *a;
            char16_t cb = *b;
            if (ca >= u'A' && ca <= u'Z') ca += 32;
            if (cb >= u'A' && cb <= u'Z') cb += 32;
            if (ca != cb) {
                eq = false;
                break;
            }
            a++;
            b++;
        }
        if (eq && *a == 0 && *b == 0) {
            return map[i].to;
        }
    }
    return family;
}

bool ShimFamilyEq(const uint16_t* a, int aLen, const uint16_t* b, int bLen) {
    if (aLen != bLen) {
        return false;
    }
    for (int i = 0; i < aLen; i++) {
        uint16_t ca = a[i];
        uint16_t cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb) {
            return false;
        }
    }
    return true;
}

CFStringRef ShimCreateCFString(const uint16_t* s, int len) {
    return CFStringCreateWithCharacters(nullptr, (const UniChar*)s, len);
}

CGColorRef ShimCreateColor(uint32_t argb) {
    CGFloat comps[4] = {
        (CGFloat)((argb >> 16) & 0xFF) / 255.0f,
        (CGFloat)((argb >> 8) & 0xFF) / 255.0f,
        (CGFloat)(argb & 0xFF) / 255.0f,
        (CGFloat)((argb >> 24) & 0xFF) / 255.0f,
    };
    return CGColorCreate(ShimColorSpace(), comps);
}

CTFontRef ShimCreateFontFromPrivate(const uint16_t* family, int familyLen, CGFloat px, int bold, int italic) {
    for (PrivateFont* e = gShimPrivateFonts; e; e = e->next) {
        if (!ShimFamilyEq(family, familyLen, e->family, e->familyLen)) {
            continue;
        }
        CTFontRef font = CTFontCreateWithFontDescriptor(e->descriptor, px, nullptr);
        if (!font) {
            return nullptr;
        }
        CTFontSymbolicTraits want = 0;
        if (bold) want |= kCTFontTraitBold;
        if (italic) want |= kCTFontTraitItalic;
        if (want) {
            CTFontRef styled = CTFontCreateCopyWithSymbolicTraits(font, px, nullptr, want, want);
            if (styled) {
                CFRelease(font);
                font = styled;
            }
        }
        return font;
    }
    return nullptr;
}

CTFontRef ShimCreateFontUnlocked(const uint16_t* family, int familyLen, float sizePt, int bold, int italic) {
    CGFloat px = sizePt * (96.0 / 72.0);
    CTFontRef priv = ShimCreateFontFromPrivate(family, familyLen, px, bold, italic);
    if (priv) {
        return priv;
    }
    char16_t familyBuf[64];
    int n = familyLen < 63 ? familyLen : 63;
    for (int i = 0; i < n; i++) {
        familyBuf[i] = (char16_t)family[i];
    }
    familyBuf[n] = 0;
    const char16_t* mapped = ShimMapFamily(familyBuf);
    int mappedLen = 0;
    while (mapped[mappedLen]) mappedLen++;
    CFStringRef name = CFStringCreateWithCharacters(nullptr, (const UniChar*)mapped, mappedLen);
    CTFontRef font = CTFontCreateWithName(name, px, nullptr);
    CFRelease(name);
    if (!font) {
        CFStringRef fallback = CFStringCreateWithCString(nullptr, "Helvetica", kCFStringEncodingUTF8);
        font = CTFontCreateWithName(fallback, px, nullptr);
        CFRelease(fallback);
    }
    CTFontSymbolicTraits want = 0;
    if (bold) want |= kCTFontTraitBold;
    if (italic) want |= kCTFontTraitItalic;
    if (want && font) {
        CTFontRef styled = CTFontCreateCopyWithSymbolicTraits(font, px, nullptr, want, want);
        if (styled) {
            CFRelease(font);
            font = styled;
        }
    }
    return font;
}

CTLineRef ShimCreateLine(const uint16_t* s, int len, CTFontRef font, uint32_t argb) {
    CFStringRef str = ShimCreateCFString(s, len);
    CGColorRef color = ShimCreateColor(argb);
    const void* keys[2] = {kCTFontAttributeName, kCTForegroundColorAttributeName};
    const void* values[2] = {font, color};
    CFDictionaryRef attrs =
        CFDictionaryCreate(nullptr, keys, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFAttributedStringRef attr = CFAttributedStringCreate(nullptr, str, attrs);
    CTLineRef line = CTLineCreateWithAttributedString(attr);
    CFRelease(attr);
    CFRelease(attrs);
    CGColorRelease(color);
    CFRelease(str);
    return line;
}

bool ShimIsCjk(uint16_t c) {
    return (c >= 0x2E80 && c <= 0xA4CF) || (c >= 0xAC00 && c <= 0xD7AF) || (c >= 0xF900 && c <= 0xFAFF);
}

} // namespace

extern "C" {

void* MacShimCreateFontContext(void* pixels, int width, int height, int stride) {
    if (!pixels || width <= 0 || height <= 0) {
        return nullptr;
    }
    auto* sc = (ShimContext*)calloc(1, sizeof(ShimContext));
    if (!sc) {
        return nullptr;
    }
    sc->height = height;
    uint32_t bitmapInfo = kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little;
    sc->ctx =
        CGBitmapContextCreate(pixels, (size_t)width, (size_t)height, 8, (size_t)stride, ShimColorSpace(), bitmapInfo);
    if (!sc->ctx) {
        free(sc);
        return nullptr;
    }
    return sc;
}

void MacShimDestroyFontContext(void* c) {
    auto* sc = (ShimContext*)c;
    if (!sc) return;
    if (sc->ctx) CGContextRelease(sc->ctx);
    free(sc);
}

void MacShimSetTransform(void* c, float a, float b, float c2, float d, float tx, float ty) {
    auto* sc = (ShimContext*)c;
    if (!sc || !sc->ctx) return;
    CGAffineTransform world = CGAffineTransformMake(a, b, c2, d, tx, ty);
    CGAffineTransform flip = CGAffineTransformMake(1, 0, 0, -1, 0, (CGFloat)sc->height);
    CGAffineTransform combined = CGAffineTransformConcat(world, flip);
    CGContextConcatCTM(sc->ctx, CGAffineTransformInvert(CGContextGetCTM(sc->ctx)));
    CGContextConcatCTM(sc->ctx, combined);
}

void MacShimSaveState(void* c) {
    auto* sc = (ShimContext*)c;
    if (sc && sc->ctx) CGContextSaveGState(sc->ctx);
}

void MacShimRestoreState(void* c) {
    auto* sc = (ShimContext*)c;
    if (sc && sc->ctx) CGContextRestoreGState(sc->ctx);
}

void MacShimFillRect(void* c, float x, float y, float w, float h, uint32_t argb) {
    auto* sc = (ShimContext*)c;
    if (!sc || !sc->ctx) return;
    CGColorRef color = ShimCreateColor(argb);
    CGContextSetFillColorWithColor(sc->ctx, color);
    CGContextFillRect(sc->ctx, CGRectMake(x, y, w, h));
    CGColorRelease(color);
}

void MacShimStrokeRect(void* c, float x, float y, float w, float h, float lineWidth, uint32_t argb) {
    auto* sc = (ShimContext*)c;
    if (!sc || !sc->ctx) return;
    CGColorRef color = ShimCreateColor(argb);
    CGContextSetStrokeColorWithColor(sc->ctx, color);
    CGContextSetLineWidth(sc->ctx, lineWidth > 0 ? lineWidth : 1.f);
    CGContextStrokeRect(sc->ctx, CGRectMake(x, y, w, h));
    CGColorRelease(color);
}

void MacShimStrokeLine(void* c, float x1, float y1, float x2, float y2, float lineWidth, uint32_t argb) {
    auto* sc = (ShimContext*)c;
    if (!sc || !sc->ctx) return;
    CGColorRef color = ShimCreateColor(argb);
    CGContextSetStrokeColorWithColor(sc->ctx, color);
    CGContextSetLineWidth(sc->ctx, lineWidth > 0 ? lineWidth : 1.f);
    CGContextMoveToPoint(sc->ctx, x1, y1);
    CGContextAddLineToPoint(sc->ctx, x2, y2);
    CGContextStrokePath(sc->ctx);
    CGColorRelease(color);
}

void MacShimFillPolygon(void* c, const float* xs, const float* ys, int count, uint32_t argb) {
    auto* sc = (ShimContext*)c;
    if (!sc || !sc->ctx || count < 3) return;
    CGColorRef color = ShimCreateColor(argb);
    CGContextSetFillColorWithColor(sc->ctx, color);
    CGContextMoveToPoint(sc->ctx, xs[0], ys[0]);
    for (int i = 1; i < count; i++) {
        CGContextAddLineToPoint(sc->ctx, xs[i], ys[i]);
    }
    CGContextClosePath(sc->ctx);
    CGContextFillPath(sc->ctx);
    CGColorRelease(color);
}

void MacShimStrokePolygon(void* c, const float* xs, const float* ys, int count, float lineWidth, uint32_t argb) {
    auto* sc = (ShimContext*)c;
    if (!sc || !sc->ctx || count < 2) return;
    CGColorRef color = ShimCreateColor(argb);
    CGContextSetStrokeColorWithColor(sc->ctx, color);
    CGContextSetLineWidth(sc->ctx, lineWidth > 0 ? lineWidth : 1.f);
    CGContextMoveToPoint(sc->ctx, xs[0], ys[0]);
    for (int i = 1; i < count; i++) {
        CGContextAddLineToPoint(sc->ctx, xs[i], ys[i]);
    }
    CGContextClosePath(sc->ctx);
    CGContextStrokePath(sc->ctx);
    CGColorRelease(color);
}

void MacShimDrawImage(void* c, const uint8_t* pixels, int width, int height, int stride, int bpp, float dx, float dy,
                      float dw, float dh, float sx, float sy, float sw, float sh) {
    auto* sc = (ShimContext*)c;
    if (!sc || !sc->ctx || !pixels || width <= 0 || height <= 0) return;
    uint8_t* temp = nullptr;
    const uint8_t* data = pixels;
    int dataStride = stride;
    if (bpp == 3) {
        dataStride = width * 4;
        temp = (uint8_t*)calloc(1, (size_t)dataStride * height);
        if (!temp) return;
        for (int y = 0; y < height; y++) {
            const uint8_t* src = pixels + (size_t)y * stride;
            uint8_t* dst = temp + (size_t)y * dataStride;
            for (int x = 0; x < width; x++) {
                dst[x * 4 + 0] = src[x * 3 + 0];
                dst[x * 4 + 1] = src[x * 3 + 1];
                dst[x * 4 + 2] = src[x * 3 + 2];
                dst[x * 4 + 3] = 0xFF;
            }
        }
        data = temp;
    }
    CGDataProviderRef provider = CGDataProviderCreateWithData(nullptr, data, (size_t)dataStride * height, nullptr);
    CGImageRef img = CGImageCreate((size_t)width, (size_t)height, 8, 32, (size_t)dataStride, ShimColorSpace(),
                                   kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little, provider, nullptr,
                                   false, kCGRenderingIntentDefault);
    CGDataProviderRelease(provider);
    if (!img) {
        free(temp);
        return;
    }
    if (sw > 0 && sh > 0) {
        CGImageRef cropped = CGImageCreateWithImageInRect(img, CGRectMake(sx, sy, sw, sh));
        if (cropped) {
            CGImageRelease(img);
            img = cropped;
        }
    }
    CGContextSaveGState(sc->ctx);
    CGContextTranslateCTM(sc->ctx, dx, dy + dh);
    CGContextScaleCTM(sc->ctx, 1, -1);
    CGContextDrawImage(sc->ctx, CGRectMake(0, 0, dw, dh), img);
    CGContextRestoreGState(sc->ctx);
    CGImageRelease(img);
    free(temp);
}

int MacShimRegisterFontData(const uint8_t* data, size_t len, uint16_t* familyOut, int familyCap) {
    if (!data || len == 0 || !familyOut || familyCap <= 0) {
        return 0;
    }
    CFDataRef cfData = CFDataCreate(nullptr, data, (CFIndex)len);
    if (!cfData) return 0;
    CFArrayRef descriptors = CTFontManagerCreateFontDescriptorsFromData(cfData);
    if (!descriptors || CFArrayGetCount(descriptors) == 0) {
        if (descriptors) CFRelease(descriptors);
        CFRelease(cfData);
        return 0;
    }
    CTFontDescriptorRef desc = (CTFontDescriptorRef)CFArrayGetValueAtIndex(descriptors, 0);
    CTFontRef font = CTFontCreateWithFontDescriptor(desc, 12.0, nullptr);
    CFStringRef fam = font ? CTFontCopyFamilyName(font) : nullptr;
    if (!fam) {
        if (font) CFRelease(font);
        CFRelease(descriptors);
        CFRelease(cfData);
        return 0;
    }
    CFIndex cfLen = CFStringGetLength(fam);
    int n = cfLen < familyCap - 1 ? (int)cfLen : familyCap - 1;
    CFStringGetCharacters(fam, CFRangeMake(0, n), (UniChar*)familyOut);
    familyOut[n] = 0;
    CFRelease(fam);
    CFRelease(font);
    CTFontDescriptorRef keptDesc = (CTFontDescriptorRef)CFRetain(desc);
    CFRelease(descriptors);

    pthread_mutex_lock(&gShimFontMutex);
    for (PrivateFont* e = gShimPrivateFonts; e; e = e->next) {
        if (ShimFamilyEq(familyOut, n, e->family, e->familyLen)) {
            pthread_mutex_unlock(&gShimFontMutex);
            CFRelease(keptDesc);
            CFRelease(cfData);
            return 1;
        }
    }
    auto* entry = (PrivateFont*)calloc(1, sizeof(PrivateFont));
    if (!entry) {
        pthread_mutex_unlock(&gShimFontMutex);
        CFRelease(keptDesc);
        CFRelease(cfData);
        return 0;
    }
    for (int i = 0; i < n; i++) {
        entry->family[i] = familyOut[i];
    }
    entry->family[n] = 0;
    entry->familyLen = n;
    entry->cfData = cfData;
    entry->descriptor = keptDesc;
    entry->next = gShimPrivateFonts;
    gShimPrivateFonts = entry;
    pthread_mutex_unlock(&gShimFontMutex);
    return 1;
}

void* MacShimGetFont(const uint16_t* family, int familyLen, float sizePt, int bold, int italic) {
    if (!family || familyLen <= 0) {
        return nullptr;
    }
    pthread_mutex_lock(&gShimFontMutex);
    CGFloat px = sizePt * (96.0 / 72.0);
    for (FontCacheEntry* e = gShimFontCache; e; e = e->next) {
        if (e->pixels == px && e->bold == bold && e->italic == italic &&
            ShimFamilyEq(e->family, e->familyLen, family, familyLen)) {
            CTFontRef result = e->font;
            pthread_mutex_unlock(&gShimFontMutex);
            return (void*)result;
        }
    }
    CTFontRef created = ShimCreateFontUnlocked(family, familyLen, sizePt, bold, italic);
    if (!created) {
        pthread_mutex_unlock(&gShimFontMutex);
        return nullptr;
    }
    auto* entry = (FontCacheEntry*)calloc(1, sizeof(FontCacheEntry));
    uint16_t* famCopy = (uint16_t*)calloc((size_t)familyLen, sizeof(uint16_t));
    memcpy(famCopy, family, (size_t)familyLen * sizeof(uint16_t));
    entry->family = famCopy;
    entry->familyLen = familyLen;
    entry->pixels = px;
    entry->bold = bold;
    entry->italic = italic;
    entry->font = created;
    CFRetain(created);
    entry->next = gShimFontCache;
    gShimFontCache = entry;
    pthread_mutex_unlock(&gShimFontMutex);
    return (void*)created;
}

float MacShimFontAscent(void* ctFont) {
    if (!ctFont) return 0.f;
    return (float)CTFontGetAscent((CTFontRef)ctFont);
}

float MacShimFontLineHeight(void* ctFont) {
    if (!ctFont) return 0.f;
    CTFontRef font = (CTFontRef)ctFont;
    return (float)(CTFontGetAscent(font) + CTFontGetDescent(font) + CTFontGetLeading(font));
}

void MacShimMeasureText(const uint16_t* s, int len, void* ctFont, float* widthOut, float* heightOut) {
    if (widthOut) *widthOut = 0;
    if (heightOut) *heightOut = 0;
    if (!s || len <= 0 || !ctFont) return;
    CTLineRef line = ShimCreateLine(s, len, (CTFontRef)ctFont, 0xFF000000);
    if (!line) return;
    CGFloat ascent = 0, descent = 0, leading = 0;
    double width = CTLineGetTypographicBounds(line, &ascent, &descent, &leading);
    if (widthOut) *widthOut = (float)width;
    if (heightOut) *heightOut = (float)(ascent + descent + leading);
    CFRelease(line);
}

int MacShimMeasureCharRelX(const uint16_t* s, int len, void* ctFont, float width, float* rel) {
    if (!s || len <= 0 || !ctFont || !rel || width <= 0) return 0;
    rel[0] = 0.f;
    rel[len] = width;
    if (len == 1) return 1;
    CTLineRef line = ShimCreateLine(s, len, (CTFontRef)ctFont, 0xFF000000);
    if (!line) return 0;
    int ok = 1;
    float prev = 0.f;
    for (int i = 1; i < len; i++) {
        CGFloat off = CTLineGetOffsetForStringIndex(line, i, nullptr);
        if (!(off > prev && off < width)) {
            ok = 0;
            break;
        }
        rel[i] = (float)off;
        prev = (float)off;
    }
    CFRelease(line);
    return ok;
}

void MacShimDrawText(void* c, const uint16_t* s, int len, void* ctFont, float x, float baselineY, uint32_t argb) {
    auto* sc = (ShimContext*)c;
    if (!sc || !sc->ctx || !s || len <= 0 || !ctFont) return;
    CTLineRef line = ShimCreateLine(s, len, (CTFontRef)ctFont, argb);
    if (!line) return;
    CGContextSaveGState(sc->ctx);
    CGContextTranslateCTM(sc->ctx, x, baselineY);
    CGContextScaleCTM(sc->ctx, 1, -1);
    CGContextSetTextMatrix(sc->ctx, CGAffineTransformIdentity);
    CGColorRef color = ShimCreateColor(argb);
    CGContextSetFillColorWithColor(sc->ctx, color);
    CGColorRelease(color);
    CGContextSetTextPosition(sc->ctx, 0, 0);
    CTLineDraw(line, sc->ctx);
    CGContextRestoreGState(sc->ctx);
    CFRelease(line);
}

int MacShimFontFilePath(const uint16_t* family, int familyLen, int bold, int italic, char* pathOut, int pathCap) {
    pthread_mutex_lock(&gShimFontMutex);
    CTFontRef font = ShimCreateFontUnlocked(family, familyLen, 16.0f, bold, italic);
    pthread_mutex_unlock(&gShimFontMutex);
    if (!font || !pathOut || pathCap <= 0) {
        if (font) CFRelease(font);
        return 0;
    }
    CFURLRef url = (CFURLRef)CTFontCopyAttribute(font, kCTFontURLAttribute);
    int ok = 0;
    if (url) {
        CFStringRef path = CFURLCopyFileSystemPath(url, kCFURLPOSIXPathStyle);
        if (path) {
            if (CFStringGetFileSystemRepresentation(path, pathOut, pathCap)) {
                ok = 1;
            }
            CFRelease(path);
        }
        CFRelease(url);
    }
    CFRelease(font);
    return ok;
}

static void ShimCollectFamilies(CFArrayRef names, MacShimFamilyCallback cb, void* userData) {
    CFIndex count = CFArrayGetCount(names);
    for (CFIndex i = 0; i < count; i++) {
        CFStringRef name = (CFStringRef)CFArrayGetValueAtIndex(names, i);
        char buf[512];
        if (CFStringGetCString(name, buf, sizeof(buf), kCFStringEncodingUTF8)) {
            cb(buf, userData);
        }
    }
}

void MacShimEnumerateFamilies(MacShimFamilyCallback cb, void* userData) {
    if (!cb) return;
    CFArrayRef names = CTFontManagerCopyAvailableFontFamilyNames();
    if (!names) return;
    ShimCollectFamilies(names, cb, userData);
    CFRelease(names);
}

void MacShimMainScreenVisibleRect(int* x, int* y, int* width, int* height) {
    if (!x || !y || !width || !height) return;
    CGRect display = CGDisplayBounds(CGMainDisplayID());
    *x = (int)display.origin.x;
    *y = 25;
    *width = (int)display.size.width;
    *height = (int)display.size.height - 25;
    if (*width <= 0 || *height <= 0) {
        *x = 0;
        *y = 25;
        *width = 1440;
        *height = 875;
    }
}

int MacShimHasFontFamily(const char* family) {
    if (!family || !family[0]) return 0;
    CFStringRef target = CFStringCreateWithCString(nullptr, family, kCFStringEncodingUTF8);
    if (!target) return 0;
    CFArrayRef names = CTFontManagerCopyAvailableFontFamilyNames();
    int found = 0;
    if (names) {
        CFIndex count = CFArrayGetCount(names);
        for (CFIndex i = 0; i < count; i++) {
            CFStringRef name = (CFStringRef)CFArrayGetValueAtIndex(names, i);
            if (CFStringCompare(name, target, kCFCompareCaseInsensitive) == kCFCompareEqualTo) {
                found = 1;
                break;
            }
        }
        CFRelease(names);
    }
    CFRelease(target);
    return found;
}

int MacShimImageSize(const uint8_t* data, size_t len, int* widthOut, int* heightOut) {
    if (widthOut) *widthOut = 0;
    if (heightOut) *heightOut = 0;
    if (!data || len == 0) return 0;
    CFDataRef cf = CFDataCreate(nullptr, data, (CFIndex)len);
    if (!cf) return 0;
    CGImageSourceRef src = CGImageSourceCreateWithData(cf, nullptr);
    int ok = 0;
    if (src) {
        CFDictionaryRef props = CGImageSourceCopyPropertiesAtIndex(src, 0, nullptr);
        if (props) {
            CFNumberRef pw = (CFNumberRef)CFDictionaryGetValue(props, kCGImagePropertyPixelWidth);
            CFNumberRef ph = (CFNumberRef)CFDictionaryGetValue(props, kCGImagePropertyPixelHeight);
            int w = 0, h = 0;
            if (pw) CFNumberGetValue(pw, kCFNumberIntType, &w);
            if (ph) CFNumberGetValue(ph, kCFNumberIntType, &h);
            if (w > 0 && h > 0) {
                if (widthOut) *widthOut = w;
                if (heightOut) *heightOut = h;
                ok = 1;
            }
            CFRelease(props);
        }
        CFRelease(src);
    }
    CFRelease(cf);
    return ok;
}

int MacShimDecodeImage(const uint8_t* data, size_t len, uint8_t* dst, int width, int height, int stride) {
    if (!data || len == 0 || !dst || width <= 0 || height <= 0) return 0;
    CFDataRef cf = CFDataCreate(nullptr, data, (CFIndex)len);
    if (!cf) return 0;
    CGImageSourceRef src = CGImageSourceCreateWithData(cf, nullptr);
    CGImageRef img = src ? CGImageSourceCreateImageAtIndex(src, 0, nullptr) : nullptr;
    int ok = 0;
    if (img) {
        CGContextRef ctx =
            CGBitmapContextCreate(dst, (size_t)width, (size_t)height, 8, (size_t)stride, ShimColorSpace(),
                                  kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
        if (ctx) {
            CGContextDrawImage(ctx, CGRectMake(0, 0, width, height), img);
            CGContextRelease(ctx);
            ok = 1;
        }
    }
    if (img) CGImageRelease(img);
    if (src) CFRelease(src);
    CFRelease(cf);
    return ok;
}

int MacShimExtractP7m(const uint8_t* data, size_t len, uint8_t** outData, size_t* outLen) {
    if (!outData || !outLen) return 0;
    *outData = nullptr;
    *outLen = 0;
    if (!data || len == 0) return 0;
    CMSDecoderRef decoder = nullptr;
    if (CMSDecoderCreate(&decoder) != errSecSuccess || !decoder) return 0;
    OSStatus status = CMSDecoderUpdateMessage(decoder, data, len);
    if (status == errSecSuccess) {
        status = CMSDecoderFinalizeMessage(decoder);
    }
    if (status != errSecSuccess) {
        CFRelease(decoder);
        return 0;
    }
    CFDataRef content = nullptr;
    status = CMSDecoderCopyContent(decoder, &content);
    CFRelease(decoder);
    if (status != errSecSuccess || !content) return 0;
    CFIndex contentLen = CFDataGetLength(content);
    int ok = 0;
    if (contentLen > 0) {
        uint8_t* buf = (uint8_t*)malloc((size_t)contentLen);
        if (buf) {
            memcpy(buf, CFDataGetBytePtr(content), (size_t)contentLen);
            *outData = buf;
            *outLen = (size_t)contentLen;
            ok = 1;
        }
    }
    CFRelease(content);
    return ok;
}

void MacShimMD5(const uint8_t* data, size_t len, uint8_t digest[16]) {
    CC_MD5(data, (CC_LONG)len, digest);
}

void MacShimSHA1(const uint8_t* data, size_t len, uint8_t digest[20]) {
    CC_SHA1(data, (CC_LONG)len, digest);
}

void MacShimSHA256(const uint8_t* data, size_t len, uint8_t digest[32]) {
    CC_SHA256(data, (CC_LONG)len, digest);
}

} // extern "C"
