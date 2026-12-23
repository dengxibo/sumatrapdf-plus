#pragma once

#include <stddef.h>

typedef void (*MacEdgeTtsCallback)(void* ctx, int event, const void* data, size_t len);

bool MacEdgeTtsStart(const char* text, const char* voice, float rate, MacEdgeTtsCallback cb, void* ctx);
void MacEdgeTtsCancel(void);
