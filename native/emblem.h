#pragma once
#include "photo.h"
#ifdef __linux__
#include <sys/mman.h>
#include <unistd.h>

// The embedded asset is immutable. After native decoding, release only
// whole pages of the compressed source. No adjacent data is touched.
static inline void bm_retire_source(Bytes bytes, size_t length) {
    long page = sysconf(_SC_PAGESIZE);
    if (page <= 0 || length < (size_t)page) return;
    uintptr_t first = ((uintptr_t)bytes + page - 1) / page * page;
    uintptr_t last = ((uintptr_t)bytes + length) / page * page;
    if (last > first) madvise((void *)first, last - first, MADV_DONTNEED);
}
#endif

// The app mark is the one piece of full-color artwork. It uses the portrait
// decoder, and the host frees it on the first frame that does not draw it.
enum { BM_EMBLEM, BM_ART_SURFACES, BM_EMBLEM_SIDE = 256 };
typedef struct { int x, y, w, h; } BMArtFrame;

static inline int bm_welcome_art(SLICE(name)) {
    return name_len == 6 && !memcmp(name, "emblem", 6) ? BM_EMBLEM : -1;
}

static inline unsigned bm_art_size(int i) { (void)i; return BM_EMBLEM_SIDE; }

static inline uint8_t *bm_art_texture(int index, BMArtFrame *frame) {
    static const uint8_t emblem[] = {
#embed "../assets/emblem.png"
    };
    if (index != BM_EMBLEM) return NULL;
    unsigned w = 0, h = 0;
    uint8_t *pixels = bm_decode_picture(emblem, sizeof emblem, &w, &h);
#ifdef __linux__
    bm_retire_source(emblem, sizeof emblem);
#endif
    if (!pixels || w != BM_EMBLEM_SIDE || h != w) { free(pixels); return NULL; }
    *frame = (BMArtFrame){0, 0, BM_EMBLEM_SIDE, BM_EMBLEM_SIDE};
    return pixels;
}
