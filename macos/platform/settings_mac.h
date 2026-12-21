#pragma once

#include <stddef.h>

struct GlobalPrefs;

TempStr MacSettingsPathTemp();
bool MacWriteFileAtomic(const char* path, const void* data, size_t len);
void MacNormalizeLoadedSettings(GlobalPrefs* prefs);
void MacPrepareSettingsForSave(GlobalPrefs* prefs);
TempStr MacResolveFontNameTemp(const char* name);
