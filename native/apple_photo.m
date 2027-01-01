#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>
#include "photo.h"
#include <math.h>

static uint8_t *decode_image(SLICE(data), unsigned *w, unsigned *h, bool reader, unsigned edge) {
    @autoreleasepool {
        NSData *bytes = [NSData dataWithBytesNoCopy:(void *)data length:data_len freeWhenDone:NO];
        NSDictionary *options = @{(__bridge NSString *)kCGImageSourceShouldCache: @NO};
        CGImageSourceRef source = CGImageSourceCreateWithData((__bridge CFDataRef)bytes,
                                                               (__bridge CFDictionaryRef)options);
        if (!source) return NULL;
        NSDictionary *info = CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(source, 0, NULL));
        NSInteger width = [info[(__bridge NSString *)kCGImagePropertyPixelWidth] integerValue];
        NSInteger height = [info[(__bridge NSString *)kCGImagePropertyPixelHeight] integerValue];
        if (width <= 0 || height <= 0 || width > 8192 || height > 8192 ||
            !bm_valid_dimensions((unsigned)width, (unsigned)height, reader, data[0] == 0xff || !memcmp(data + 4, "ftyp", 4))) {
            CFRelease(source);
            return NULL;
        }
        if (reader && edge == BM_POSTER_HEIGHT) {
            unsigned w0 = (unsigned)width, h0 = (unsigned)height;
            bm_fit_picture(&w0, &h0);
            edge = MAX(w0, h0);
        }
        NSDictionary *crop = @{(__bridge NSString *)kCGImageSourceCreateThumbnailFromImageAlways: @YES,
                               (__bridge NSString *)kCGImageSourceCreateThumbnailWithTransform: @YES,
                               (__bridge NSString *)kCGImageSourceThumbnailMaxPixelSize: @(edge)};
        CGImageRef image = CGImageSourceCreateThumbnailAtIndex(source, 0, (__bridge CFDictionaryRef)crop);
        CFRelease(source);
        if (!image) return NULL;
        *w = (unsigned)CGImageGetWidth(image);
        *h = (unsigned)CGImageGetHeight(image);
        if (!bm_valid_dimensions(*w, *h, reader, false)) { CGImageRelease(image); return NULL; }
        uint8_t *pixels = calloc((size_t)*w * *h, 4);
        CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGContextRef context = pixels && space ?
            CGBitmapContextCreate(pixels, *w, *h, 8, *w * 4, space,
                                  kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedFirst) : NULL;
        if (space) CGColorSpaceRelease(space);
        if (context) {
            CGContextDrawImage(context, CGRectMake(0, 0, *w, *h), image);
            CGContextRelease(context);
        } else { free(pixels); pixels = NULL; }
        CGImageRelease(image);
        return pixels;
    }
}

uint8_t *bm_decode_apple(SLICE(data), unsigned *w, unsigned *h, bool reader) {
    return decode_image(data, data_len, w, h, reader, reader ? BM_POSTER_HEIGHT : BM_FACE_LIMIT);
}

// Draw only the first page into a bounded bitmap. A preview never opens a
// document viewer, follows a link, runs actions or writes a temporary PDF.
static uint8_t *first_page(SLICE(data), unsigned *w, unsigned *h, unsigned edge) {
    CGDataProviderRef bytes = CGDataProviderCreateWithData(NULL, data, data_len, NULL);
    if (!bytes) return NULL;
    CGPDFDocumentRef doc = CGPDFDocumentCreateWithProvider(bytes);
    CGDataProviderRelease(bytes);
    if (!doc) return NULL;
    CGPDFPageRef page = CGPDFDocumentIsUnlocked(doc) ? CGPDFDocumentGetPage(doc, 1) : NULL;
    uint8_t *pixels = NULL;
    if (page) {
        CGRect crop = CGPDFPageGetBoxRect(page, kCGPDFCropBox);
        bool rotated = CGPDFPageGetRotationAngle(page) % 180 != 0;
        CGFloat width = rotated ? crop.size.height : crop.size.width;
        CGFloat height = rotated ? crop.size.width : crop.size.height;
        if (width > 0 && height > 0 && width <= 50000 && height <= 50000) {
            double ratio = edge / fmax(width, height);
            *w = (unsigned)round(width * ratio);
            *h = (unsigned)round(height * ratio);
            if (*w > 2 && *h > 2 && *w <= edge && *h <= edge) {
                pixels = calloc((size_t)*w * *h, 4);
                CGColorSpaceRef rgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
                CGContextRef ctx = pixels && rgb ? CGBitmapContextCreate(pixels, *w, *h, 8, *w * 4, rgb,
                                        kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedFirst) : NULL;
                if (rgb) CGColorSpaceRelease(rgb);
                if (ctx) {
                    CGRect bounds = CGRectMake(0, 0, *w, *h);
                    CGContextSetRGBFillColor(ctx, 1, 1, 1, 1);
                    CGContextFillRect(ctx, bounds);
                    CGContextConcatCTM(ctx, CGPDFPageGetDrawingTransform(page, kCGPDFCropBox, bounds, 0, true));
                    CGContextDrawPDFPage(ctx, page);
                    CGContextRelease(ctx);
                } else { free(pixels); pixels = NULL; }
            }
        }
    }
    CGPDFDocumentRelease(doc);
    return pixels;
}

uint8_t *bm_apple_file(SLICE(data), unsigned *w, unsigned *h, unsigned edge) {
    if (data_len < 12) return NULL;
    if (!memcmp(data, "%PDF-", 5)) return first_page(data, data_len, w, h, edge);
    bool supported = !memcmp(data, "\xff\xd8\xff", 3) || !memcmp(data, "\x89PNG\r\n\x1a\n", 8) ||
        !memcmp(data, "GIF87a", 6) || !memcmp(data, "GIF89a", 6) ||
        (!memcmp(data, "RIFF", 4) && !memcmp(data + 8, "WEBP", 4)) ||
        (!memcmp(data + 4, "ftyp", 4) && (!memcmp(data + 8, "heic", 4) ||
            !memcmp(data + 8, "heix", 4) || !memcmp(data + 8, "mif1", 4) || !memcmp(data + 8, "avif", 4)));
    return supported ? decode_image(data, data_len, w, h, true, edge) : NULL;
}
