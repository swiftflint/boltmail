#pragma once
#include "window.h"

// Calls back only on the UI thread, within the dynamic extent of bm_next.
// Drop duplicate size notifications from the view and window delegates.
extern int32_t bm_live_reflow(uint64_t owner, int64_t width, int64_t height,
                              int64_t control_right, int64_t control_y);
typedef struct {
    uint64_t owner;
    Input last;
    bool tracking, drawing;
} BMLiveResize;

static inline bool bm_live_size(BMLiveResize *live, Input size) {
    if (!live->tracking || !live->owner || live->drawing || size.width < 1 || size.height < 1)
        return false;
    Input last = live->last;
    if (size.width == last.width && size.height == last.height &&
        size.x == last.x && size.y == last.y) return true;
    live->drawing = true;
    int32_t painted = bm_live_reflow(live->owner, size.width, size.height, size.x, size.y);
    live->drawing = false;
    if (painted) live->last = size;
    return painted != 0;
}
