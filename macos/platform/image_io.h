#pragma once

#include <stddef.h>

typedef struct MacImageSaveRequest {
    int format;
    int cropX;
    int cropY;
    int cropW;
    int cropH;
    int outW;
    int outH;
    int quality;
} MacImageSaveRequest;

int MacWriteImageFromBgra(const unsigned char* pixels, int width, int height, int stride,
                          const MacImageSaveRequest* request, const char* destPath, char* error, size_t errorCap);
