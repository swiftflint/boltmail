#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

// See Window.haptic in src/ui/haptics.blood. AppKit only receives pulses
// accepted by this gate. No timers or missed pulses to replay later.
enum {
    BM_HAPTIC_STATE, BM_HAPTIC_ALIGN, BM_HAPTIC_LEVEL, BM_HAPTIC_CONFIRM, BM_HAPTIC_TOGGLE
};

struct BMHaptics {
    bool disabled, live, moved;
    int width, height;
    int64_t last;
};

static inline bool bm_pulse(struct BMHaptics *h, int64_t now, int gap) {
    if (h->disabled || (h->last && now - h->last < gap)) return false;
    h->last = now;
    return true;
}

static inline void bm_resize_begin(struct BMHaptics *h, int width, int height) {
    h->live = !h->disabled;
    h->moved = false;
    h->width = width;
    h->height = height;
}

static inline bool bm_resize_step(struct BMHaptics *h, int width, int height, int64_t now) {
    if (!h->live || h->disabled) return false;
    // Measure displacement in points, not accumulated pointer travel. A
    // diagonal move is one gesture. Ignore jitter and repeated resize events.
    int distance = h->moved ? 120 : 4;
    if (abs(width - h->width) < distance && abs(height - h->height) < distance) return false;
    h->moved = true;
    h->width = width;
    h->height = height;
    return bm_pulse(h, now, 130);
}

static inline bool bm_resize_end(struct BMHaptics *h, int64_t now) {
    bool changed = h->live && h->moved;
    h->live = h->moved = false;
    return changed && bm_pulse(h, now, 100);
}
