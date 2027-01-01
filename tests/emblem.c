#include <assert.h>
#include <math.h>
#include "emblem.h"

int main(void) {
    BMArtFrame frame = {0};
    assert(bm_welcome_art((Bytes)"emblem", 6) == BM_EMBLEM && bm_welcome_art((Bytes)"banner", 6) == -1);
    assert(!bm_art_texture(BM_ART_SURFACES, &frame));
    uint8_t *pixels = bm_art_texture(BM_EMBLEM, &frame);
    assert(pixels && frame.w == BM_EMBLEM_SIDE && frame.h == BM_EMBLEM_SIDE);
    assert(!pixels[3]); // The corners are clear.
    for (int i = 0; i < frame.w * frame.h; ++i) {
        const uint8_t *p = pixels + 4 * i;
        assert(p[0] <= p[3] && p[1] <= p[3] && p[2] <= p[3]);
    }
    free(pixels);
    return 0;
}
