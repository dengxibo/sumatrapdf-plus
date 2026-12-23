#pragma once

#include <stdint.h>

#include "core_api.h"

int32_t CoreHostThemeSet(const char* name);
void CoreHostThemeInfo(CoreThemeInfo* out);
void CoreHostEmitEvent(int32_t event, const char* path, void* engine);
void CoreHostEmitSimpleEvent(int32_t event, int32_t arg0, int32_t arg1);
