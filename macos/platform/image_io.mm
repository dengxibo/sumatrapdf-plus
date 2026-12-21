#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#include <stdio.h>
#include <string.h>

#include "image_io.h"

static void SetImageError(char* error, size_t cap, const char* message) {
    if (error && cap > 0) {
        snprintf(error, cap, "%s", message ? message : "image encode failed");
    }
}

int MacWriteImageFromBgra(const unsigned char* pixels, int width, int height, int stride,
                          const MacImageSaveRequest* request, const char* destPath, char* error, size_t errorCap) {
    if (error && errorCap > 0) error[0] = 0;
    if (!pixels || width <= 0 || height <= 0 || !request || !destPath || !destPath[0]) {
        SetImageError(error, errorCap, "invalid image parameters");
        return 1;
    }
    int cx = request->cropX;
    int cy = request->cropY;
    int cw = request->cropW > 0 ? request->cropW : width;
    int ch = request->cropH > 0 ? request->cropH : height;
    if (cx < 0) cx = 0;
    if (cy < 0) cy = 0;
    if (cx + cw > width) cw = width - cx;
    if (cy + ch > height) ch = height - cy;
    if (cw <= 0 || ch <= 0) {
        SetImageError(error, errorCap, "empty crop rectangle");
        return 1;
    }
    int outW = request->outW > 0 ? request->outW : cw;
    int outH = request->outH > 0 ? request->outH : ch;
    if (outW > 10000 || outH > 10000) {
        SetImageError(error, errorCap, "output image too large");
        return 1;
    }
    @autoreleasepool {
        CGColorSpaceRef colorSpace = CGColorSpaceCreateDeviceRGB();
        if (!colorSpace) {
            SetImageError(error, errorCap, "failed to create color space");
            return 1;
        }
        CGDataProviderRef provider = CGDataProviderCreateWithData(nullptr, pixels, (size_t)stride * height, nullptr);
        if (!provider) {
            CGColorSpaceRelease(colorSpace);
            SetImageError(error, errorCap, "failed to create data provider");
            return 1;
        }
        CGBitmapInfo bitmapInfo = (CGBitmapInfo)(kCGBitmapByteOrder32Little | kCGImageAlphaNoneSkipFirst);
        CGImageRef source = CGImageCreate(width, height, 8, 32, (size_t)stride, colorSpace, bitmapInfo, provider,
                                          nullptr, false, kCGRenderingIntentDefault);
        CGDataProviderRelease(provider);
        if (!source) {
            CGColorSpaceRelease(colorSpace);
            SetImageError(error, errorCap, "failed to create source image");
            return 1;
        }
        CGImageRef cropped = CGImageCreateWithImageInRect(source, CGRectMake(cx, cy, cw, ch));
        CGImageRelease(source);
        if (!cropped) {
            CGColorSpaceRelease(colorSpace);
            SetImageError(error, errorCap, "failed to crop image");
            return 1;
        }
        CGContextRef ctx =
            CGBitmapContextCreate(nullptr, (size_t)outW, (size_t)outH, 8, (size_t)outW * 4, colorSpace, bitmapInfo);
        if (!ctx) {
            CGImageRelease(cropped);
            CGColorSpaceRelease(colorSpace);
            SetImageError(error, errorCap, "failed to create bitmap context");
            return 1;
        }
        CGContextSetRGBFillColor(ctx, 1, 1, 1, 1);
        CGContextFillRect(ctx, CGRectMake(0, 0, outW, outH));
        CGContextSetInterpolationQuality(ctx, kCGInterpolationHigh);
        CGContextDrawImage(ctx, CGRectMake(0, 0, outW, outH), cropped);
        CGImageRef output = CGBitmapContextCreateImage(ctx);
        CGContextRelease(ctx);
        CGImageRelease(cropped);
        CGColorSpaceRelease(colorSpace);
        if (!output) {
            SetImageError(error, errorCap, "failed to create output image");
            return 1;
        }
        CFStringRef type = CFSTR("public.png");
        if (request->format == 1) {
            type = CFSTR("public.jpeg");
        } else if (request->format == 2) {
            type = CFSTR("public.tiff");
        }
        NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:destPath]];
        CGImageDestinationRef dest = CGImageDestinationCreateWithURL((CFURLRef)url, type, 1, nullptr);
        if (!dest) {
            CGImageRelease(output);
            SetImageError(error, errorCap, "failed to create image destination");
            return 1;
        }
        if (request->format == 1) {
            double quality = (double)(request->quality > 0 ? request->quality : 90) / 100.0;
            if (quality > 1.0) quality = 1.0;
            NSDictionary* props =
                [NSDictionary dictionaryWithObject:[NSNumber numberWithDouble:quality]
                                            forKey:(NSString*)kCGImageDestinationLossyCompressionQuality];
            CGImageDestinationAddImage(dest, output, (CFDictionaryRef)props);
        } else {
            CGImageDestinationAddImage(dest, output, nullptr);
        }
        bool ok = CGImageDestinationFinalize(dest);
        CFRelease(dest);
        CGImageRelease(output);
        if (!ok) {
            SetImageError(error, errorCap, "failed to write image file");
            return 1;
        }
        return 0;
    }
}
