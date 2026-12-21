#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void* MacShimCreateFontContext(void* pixels, int width, int height, int stride);
void MacShimDestroyFontContext(void* ctx);
void MacShimSetTransform(void* ctx, float a, float b, float c, float d, float tx, float ty);
void MacShimSaveState(void* ctx);
void MacShimRestoreState(void* ctx);
void MacShimFillRect(void* ctx, float x, float y, float w, float h, uint32_t argb);
void MacShimStrokeRect(void* ctx, float x, float y, float w, float h, float lineWidth, uint32_t argb);
void MacShimStrokeLine(void* ctx, float x1, float y1, float x2, float y2, float lineWidth, uint32_t argb);
void MacShimFillPolygon(void* ctx, const float* xs, const float* ys, int count, uint32_t argb);
void MacShimStrokePolygon(void* ctx, const float* xs, const float* ys, int count, float lineWidth, uint32_t argb);
void MacShimDrawImage(void* ctx, const uint8_t* pixels, int width, int height, int stride, int bpp, float dx, float dy,
                      float dw, float dh, float sx, float sy, float sw, float sh);

int MacShimRegisterFontData(const uint8_t* data, size_t len, uint16_t* familyOut, int familyCap);
void* MacShimGetFont(const uint16_t* family, int familyLen, float sizePt, int bold, int italic);
float MacShimFontAscent(void* ctFont);
float MacShimFontLineHeight(void* ctFont);
void MacShimMeasureText(const uint16_t* s, int len, void* ctFont, float* widthOut, float* heightOut);
int MacShimMeasureCharRelX(const uint16_t* s, int len, void* ctFont, float width, float* rel);
void MacShimDrawText(void* ctx, const uint16_t* s, int len, void* ctFont, float x, float baselineY, uint32_t argb);
int MacShimFontFilePath(const uint16_t* family, int familyLen, int bold, int italic, char* pathOut, int pathCap);

typedef void (*MacShimFamilyCallback)(const char* family, void* userData);
void MacShimEnumerateFamilies(MacShimFamilyCallback cb, void* userData);
int MacShimHasFontFamily(const char* family);
void MacShimMainScreenVisibleRect(int* x, int* y, int* width, int* height);

int MacShimImageSize(const uint8_t* data, size_t len, int* widthOut, int* heightOut);
int MacShimDecodeImage(const uint8_t* data, size_t len, uint8_t* dst, int width, int height, int stride);
int MacShimExtractP7m(const uint8_t* data, size_t len, uint8_t** outData, size_t* outLen);
void MacShimMD5(const uint8_t* data, size_t len, uint8_t digest[16]);
void MacShimSHA1(const uint8_t* data, size_t len, uint8_t digest[20]);
void MacShimSHA256(const uint8_t* data, size_t len, uint8_t digest[32]);

#ifdef __cplusplus
}
#endif
