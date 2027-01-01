#include "haptics.h"
#include <assert.h>

int main(void) {
    struct BMHaptics h = {0};
    // Programmatic resize, ordinary click and sub-threshold drift stay silent.
    assert(!bm_resize_step(&h, 1100, 900, 1000));
    bm_resize_begin(&h, 1100, 900);
    assert(!bm_resize_step(&h, 1102, 898, 1010));
    assert(!bm_resize_end(&h, 1300));

    bm_resize_begin(&h, 1100, 900);
    assert(bm_resize_step(&h, 1096, 900, 1400));
    assert(!bm_resize_step(&h, 1096, 900, 1550));
    assert(!bm_resize_step(&h, 1102, 898, 1580));
    assert(bm_resize_step(&h, 1216, 1020, 1590)); // diagonal, one tap
    assert(!bm_resize_step(&h, 1376, 1020, 1600)); // too soon
    assert(!bm_resize_step(&h, 1376, 1020, 1800)); // no replay at rest
    assert(bm_resize_step(&h, 1376, 900, 1810));
    assert(!bm_resize_end(&h, 1820)); // no double tap on release
    assert(!bm_resize_step(&h, 1600, 1000, 2000));

    bm_resize_begin(&h, 1600, 1000);
    assert(bm_resize_step(&h, 1600, 1010, 2050));
    assert(bm_resize_end(&h, 2250));
    assert(!bm_resize_end(&h, 2260));
    assert(!bm_pulse(&h, 2300, 80));
    assert(bm_pulse(&h, 2330, 80));

    h.disabled = true;
    bm_resize_begin(&h, 800, 700);
    assert(!bm_resize_step(&h, 1200, 700, 3000));
    assert(!bm_resize_end(&h, 3150));
    assert(!bm_pulse(&h, 3500, 80));
    return 0;
}
