// Read one trusted, locally rasterized icon and write premultiplied BGRA.
#include <cairo.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static cairo_status_t read_chunk(void *stream, unsigned char *data, unsigned int n) {
    return fread(data, 1, n, stream) == n ? CAIRO_STATUS_SUCCESS : CAIRO_STATUS_READ_ERROR;
}

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    int side = atoi(argv[1]);
    if (side <= 0 || side > 64) return 2;
    cairo_surface_t *image = cairo_image_surface_create_from_png_stream(read_chunk, stdin);
    if (cairo_surface_status(image) || cairo_image_surface_get_width(image) != side ||
        cairo_image_surface_get_height(image) != side) return 1;
    cairo_format_t format = cairo_image_surface_get_format(image);
    if (format != CAIRO_FORMAT_RGB24 && format != CAIRO_FORMAT_ARGB32) return 1;
    int stride = cairo_image_surface_get_stride(image);
    unsigned char *pixels = cairo_image_surface_get_data(image);
    for (int y = 0; y < side; ++y) {
        const uint32_t *row = (const uint32_t *)(pixels + y*stride);
        for (int x = 0; x < side; ++x) {
            uint32_t p = row[x];
            putchar(p & 255);
            putchar((p >> 8) & 255);
            putchar((p >> 16) & 255);
            putchar(format == CAIRO_FORMAT_RGB24 ? 255 : (p >> 24) & 255);
        }
    }
    cairo_surface_destroy(image);
    return fflush(stdout) ? 1 : 0;
}
