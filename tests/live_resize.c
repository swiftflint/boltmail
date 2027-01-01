#include <assert.h>
#include "live_resize.h"

// Exercise the same gate as the macOS and Windows event pumps. A redraw
// can cause another layout notification before returning to the pump.
static BMLiveResize gate;
static unsigned draws;
static bool accept = true;

int32_t bm_live_reflow(uint64_t owner, int64_t w, int64_t h, int64_t x, int64_t y) {
    assert(owner == 42 && w > 0 && h > 0 && gate.drawing);
    ++draws;
    assert(!bm_live_size(&gate, (Input){.width = w, .height = h, .x = x, .y = y}));
    return accept;
}

int main(void) {
    Input event = {.kind=BM_RESIZE, .width=1140, .height=708, .x=88, .y=25};
    assert(!bm_live_size(&gate, event));
    gate.tracking = true;
    assert(!bm_live_size(&gate, event));
    gate.owner = 42;
    assert(!bm_live_size(&gate, (Input){0}));
    assert(bm_live_size(&gate, event) && draws == 1);
    assert(bm_live_size(&gate, event) && draws == 1);
    event.y = 28;
    assert(bm_live_size(&gate, event) && draws == 2);
    for (int i = 1; i <= 160; ++i) {
        event.width += i < 80 ? 2 : -2;
        event.height += i < 80 ? 3 : -3;
        assert(bm_live_size(&gate, event) && !gate.drawing);
        assert(gate.last.width == event.width && gate.last.height == event.height);
    }
    assert(draws == 162);
    accept = false;
    event.height++;
    assert(!bm_live_size(&gate, event) && !gate.drawing);
    accept = true;
    assert(bm_live_size(&gate, event) && draws == 164);
    gate.tracking = false;
    assert(!bm_live_size(&gate, event));
    return 0;
}
