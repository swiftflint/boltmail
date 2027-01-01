// Host-only packer for builds which already link zlib. Preserve the
// name table and random access to each scale. Only compress the pixels.
#include "pixels.h"
#include <zlib.h>

int main(void) {
    const size_t count = sizeof bitmaps / sizeof bitmaps[0];
    uint8_t raw[BM_ICON_CAPACITY], compressed[BM_ICON_CAPACITY + 128];
    puts("#define BM_DEFLATE_ICONS 1");
    for (size_t i = 0; i < count; ++i) {
        const Bitmap *b = &bitmaps[i];
        for (int scale = 1; scale <= 2; ++scale) {
            unsigned side = b->size * scale;
            uLongf n = sizeof compressed;
            if (!bm_unpack(b, scale == 2, raw, sizeof raw) ||
                compress2(compressed, &n, raw, side * side * b->channels, Z_BEST_COMPRESSION) != Z_OK) return 1;
            printf("static const uint8_t i%zu_%d[] = {", i, scale);
            for (size_t j = 0; j < n; ++j) printf("%u,", compressed[j]);
            puts("};");
        }
    }
    puts("static const Bitmap bitmaps[] = {");
    for (size_t i = 0; i < count; ++i) {
        const Bitmap *b = &bitmaps[i];
        printf("    {\"%s\",%u,%u,sizeof i%zu_1,sizeof i%zu_2,i%zu_1,i%zu_2},\n",
               b->name, b->size, b->channels, i, i, i, i);
    }
    puts("};");
    return ferror(stdout) || fflush(stdout);
}
