#pragma once
#include "bitmaps.h"
#ifdef BM_DEFLATE_ICONS
#include <zlib.h>
#endif

// Only the compiled-in resources pass through this decoder. The largest
// sender mark is 48 × 48 with four premultiplied bytes per pixel.
enum { BM_ICON_CAPACITY = 48 * 48 * 4 };

static inline bool bm_unpack(const Bitmap *b, bool high, uint8_t *out, size_t capacity) {
    const uint8_t *src = high ? b->two : b->one;
    size_t left = high ? b->len2 : b->len1;
    size_t side = (size_t)b->size * (1 + high);
    size_t channels = b->channels;
    size_t remaining = side * side * channels;
    if ((channels != 1 && channels != 4) || remaining > capacity) return false;
#ifdef BM_DEFLATE_ICONS
    uLongf n = remaining;
    return uncompress(out, &n, src, left) == Z_OK && n == remaining;
#else
    while (left) {
        uint8_t code = *src++;
        --left;
        size_t count = 1 + (code < 128 ? code : code & 63);
        size_t n = count * channels;
        if (n > remaining) return false;
        if (code >= 192) memset(out, 0, n);
        else if (code >= 128) {
            if (left < channels) return false;
            if (channels == 1) memset(out, src[0], count);
            else for (size_t i = 0; i < n; i += 4) memcpy(out + i, src, 4);
            src += channels;
            left -= channels;
        } else {
            if (left < n) return false;
            memcpy(out, src, n);
            src += n;
            left -= n;
        }
        remaining -= n;
        out += n;
    }
    return remaining == 0;
#endif
}
