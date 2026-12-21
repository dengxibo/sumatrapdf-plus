#pragma once

#include "utils/BaseUtil.h"

#include <stddef.h>

typedef void (*OcrModelProgressFn)(int percent, int state, const char* name);

int OcrModelsEnsure(OcrModelProgressFn fn, char** errOut);
TempStr OcrModelsDirTemp();
TempStr OcrModelsManifestPathTemp();
int OcrModelsCheckMissing(char** firstMissingOut, char** errOut);
