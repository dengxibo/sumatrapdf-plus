#pragma once

#include <stddef.h>

typedef struct MacHttpResult {
    int status;
    char* body;
    size_t bodyLen;
    char* error;
} MacHttpResult;

int MacHttpRequest(const char* url, const char* method, const char* headersJson, const char* body, int timeoutMs,
                   MacHttpResult* out);
int MacHttpDownload(const char* url, const char* destPath, int timeoutMs, MacHttpResult* out);
void MacHttpResultFree(MacHttpResult* result);
