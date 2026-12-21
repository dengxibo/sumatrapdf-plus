#pragma once

#include "../compat/gdiplus/gdiplus.h"

void MacMeasureTextRun(Gdiplus::Graphics* g, Gdiplus::Font* font, const WCHAR* s, int len, float* widthOut,
                       float* heightOut);
float MacFontAscent(Gdiplus::Graphics* g, Gdiplus::Font* font);
float MacFontLineHeight(Gdiplus::Graphics* g, Gdiplus::Font* font);
void MacDrawTextRun(Gdiplus::Graphics* g, Gdiplus::Font* font, const WCHAR* s, int len, float x, float y,
                    Gdiplus::Color color);
bool MacMeasureCharRelX(Gdiplus::Graphics* g, Gdiplus::Font* font, const WCHAR* s, int len, float width, float* rel);
void MacDrawTextWithRel(Gdiplus::Graphics* g, Gdiplus::Font* font, const WCHAR* s, int len, float x, float y,
                        const float* rel, int relLen, Gdiplus::Color color, bool rtl);
bool MacRegisterPrivateFont(const ByteSlice& data, WCHAR* familyOut, int familyCap);
