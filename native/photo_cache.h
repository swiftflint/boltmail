#pragma once
#include "photo.h"

// Small native LRU on the window thread. The account photo is touched by
// every frame. Other slots can be restored from encrypted storage on demand.
// The host supplies PhotoSurface and the three photo_* drawing primitives.
enum { BM_RESIDENT_PHOTOS = 48 };
typedef struct {
    int32_t key;
    uint64_t use;
    PhotoSurface surface;
} PhotoSlot;
static PhotoSlot resident[BM_RESIDENT_PHOTOS];
static uint64_t photo_clock;

static PhotoSurface cached_photo(int32_t key) {
    for (unsigned i = 0; i < BM_RESIDENT_PHOTOS; i++) {
        PhotoSlot *p = &resident[i];
        if (p->surface && p->key == key) {
            p->use = ++photo_clock;
            return p->surface;
        }
    }
    return (PhotoSurface)0;
}

int32_t bm_portrait_put(int32_t key, SLICE(pixels)) {
    if (pixels_len && (!pixels || pixels_len != BM_FACE_BYTES || key < 0)) return 0;
    PhotoSlot *oldest = resident;
    for (unsigned i = 0; i < BM_RESIDENT_PHOTOS; i++) {
        PhotoSlot *p = &resident[i];
        if (p->surface && (key < 0 || p->key == key)) {
            photo_release(p->surface);
            *p = (PhotoSlot){0};
        }
        if (p->use < oldest->use) oldest = p;
    }
    if (!pixels_len) return 1;
    PhotoSurface surface = photo_create(pixels);
    if (!surface) return 0;
    if (oldest->surface) photo_release(oldest->surface);
    *oldest = (PhotoSlot){key, ++photo_clock, surface};
    return 1;
}

int32_t bm_portrait(int32_t key, int64_t x, int64_t y, int64_t size) {
    if (key < 0 || size < 1 || size > 96) return 0;
    PhotoSurface surface = cached_photo(key);
    if (!surface) return 0;
    photo_paint(surface, key, x, y, size);
    return 1;
}
