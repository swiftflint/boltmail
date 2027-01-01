#include "photo.h"

#if defined(__APPLE__)
#define decode bm_decode_apple
#elif defined(_WIN32)
#include <wincodec.h>

static uint8_t *decode(SLICE(data), unsigned *w, unsigned *h, bool reader) {
    HRESULT init = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    // The welcome screen may already run in a single-threaded apartment.
    if (FAILED(init) && init != RPC_E_CHANGED_MODE) return NULL;
    IWICImagingFactory *factory = NULL;
    IWICStream *stream = NULL;
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICFormatConverter *convert = NULL;
    IWICBitmapScaler *scaler = NULL;
    uint8_t *pixels = NULL;
    // Use only known system bitmap decoders, never a file extension,
    // shell handler or a codec selected by a sender-controlled MIME type.
    const GUID *codec = data[0] == 0xff ? &CLSID_WICJpegDecoder :
                        data[0] == 'G' ? &CLSID_WICGifDecoder : &CLSID_WICPngDecoder;
    if (FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                &IID_IWICImagingFactory, (void **)&factory)) ||
        FAILED(IWICImagingFactory_CreateStream(factory, &stream)) ||
        FAILED(IWICStream_InitializeFromMemory(stream, (BYTE *)data, (DWORD)data_len)) ||
        FAILED(CoCreateInstance(codec, NULL, CLSCTX_INPROC_SERVER, &IID_IWICBitmapDecoder, (void **)&decoder)) ||
        FAILED(IWICBitmapDecoder_Initialize(decoder, (IStream *)stream, WICDecodeMetadataCacheOnDemand)) ||
        FAILED(IWICBitmapDecoder_GetFrame(decoder, 0, &frame)) ||
        FAILED(IWICBitmapFrameDecode_GetSize(frame, w, h)) || !bm_valid_dimensions(*w, *h, reader, data[0] == 0xff)) goto done;
    IWICBitmapSource *input = (IWICBitmapSource *)frame;
    if (reader && (*w > BM_IMAGE_EDGE || *h > BM_POSTER_HEIGHT)) {
        bm_fit_picture(w, h);
        if (!*w || !*h || FAILED(IWICImagingFactory_CreateBitmapScaler(factory, &scaler)) ||
            FAILED(IWICBitmapScaler_Initialize(scaler, input, *w, *h, WICBitmapInterpolationModeFant))) goto done;
        input = (IWICBitmapSource *)scaler;
    }
    if (FAILED(IWICImagingFactory_CreateFormatConverter(factory, &convert)) ||
        FAILED(IWICFormatConverter_Initialize(convert, input, &GUID_WICPixelFormat32bppPBGRA,
               WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom))) goto done;
    unsigned n = *w * *h * 4u;
    pixels = malloc(n);
    if (pixels && FAILED(IWICFormatConverter_CopyPixels(convert, NULL, *w * 4u, n, pixels))) {
        free(pixels);
        pixels = NULL;
    }
done:
    if (convert) IWICFormatConverter_Release(convert);
    if (scaler) IWICBitmapScaler_Release(scaler);
    if (frame) IWICBitmapFrameDecode_Release(frame);
    if (decoder) IWICBitmapDecoder_Release(decoder);
    if (stream) IWICStream_Release(stream);
    if (factory) IWICImagingFactory_Release(factory);
    if (SUCCEEDED(init)) CoUninitialize();
    return pixels;
}
#else
#include <dlfcn.h>
#include <jpeglib.h>
#include <png.h>
#include <setjmp.h>

// Resolve codecs only when an image is actually requested. Signed-in
// mailboxes without photos never need a decoder.
#define LOAD(fn) __typeof__(&fn) call_##fn = dlsym(lib, #fn); if (!call_##fn) return NULL
static uint8_t *png_pixels(void *lib, SLICE(data), unsigned *w, unsigned *h, bool reader) {
    LOAD(png_image_begin_read_from_memory);
    LOAD(png_image_finish_read);
    LOAD(png_image_free);
    png_image img = {.version = PNG_IMAGE_VERSION};
    uint8_t *pixels = NULL;
    if (!call_png_image_begin_read_from_memory(&img, data, data_len) ||
        !bm_valid_dimensions(img.width, img.height, reader, false)) goto done;
    *w = img.width;
    *h = img.height;
    img.format = PNG_FORMAT_BGRA;
    pixels = malloc(PNG_IMAGE_SIZE(img));
    if (pixels && !call_png_image_finish_read(&img, NULL, pixels, 0, NULL)) {
        free(pixels);
        pixels = NULL;
    }
    if (pixels) {
        for (size_t i = 0; i < (size_t)*w * *h * 4u; i += 4) {
            unsigned a = pixels[i + 3];
            for (int c = 0; c < 3; c++) pixels[i + c] = (uint8_t)((pixels[i + c] * a + 127) / 255);
        }
    }
done:
    call_png_image_free(&img);
    return pixels;
}

struct PhotoJPEG {
    struct jpeg_error_mgr errors;
    struct jpeg_decompress_struct image;
    jmp_buf abort;
    uint8_t *pixels;
};
static void jpeg_abort_photo(j_common_ptr c) {
    struct PhotoJPEG *state = (struct PhotoJPEG *)c->err;
    longjmp(state->abort, 1);
}
static void jpeg_warning(j_common_ptr c, int level) {
    if (level < 0) jpeg_abort_photo(c);
}

static uint8_t *jpeg_pixels(void *lib, SLICE(data), unsigned *w, unsigned *h, bool reader) {
    LOAD(jpeg_std_error);
    LOAD(jpeg_CreateDecompress);
    LOAD(jpeg_mem_src);
    LOAD(jpeg_read_header);
    LOAD(jpeg_start_decompress);
    LOAD(jpeg_read_scanlines);
    LOAD(jpeg_finish_decompress);
    LOAD(jpeg_destroy_decompress);
    struct PhotoJPEG *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    struct jpeg_decompress_struct *c = &s->image;
    c->err = call_jpeg_std_error(&s->errors);
    s->errors.error_exit = jpeg_abort_photo;
    s->errors.emit_message = jpeg_warning;
    if (setjmp(s->abort)) goto fail;
    call_jpeg_CreateDecompress(c, JPEG_LIB_VERSION, sizeof *c);
    call_jpeg_mem_src(c, data, data_len);
    if (call_jpeg_read_header(c, TRUE) != JPEG_HEADER_OK ||
        !bm_valid_dimensions(c->image_width, c->image_height, reader, true)) goto fail;
    if (reader) {
        c->scale_num = 1;
        c->scale_denom = 1;
        // Use the nearest larger decoder scale before the final reduction.
        while (c->scale_denom < 8 && (c->image_width >= 2 * c->scale_denom * BM_IMAGE_EDGE ||
               c->image_height >= 2 * c->scale_denom * BM_POSTER_HEIGHT)) c->scale_denom *= 2;
    }
#ifdef JCS_EXTENSIONS
    c->out_color_space = JCS_EXT_BGRA;
#else
    c->out_color_space = JCS_RGB;
#endif
    if (!call_jpeg_start_decompress(c) || !bm_valid_dimensions(c->output_width, c->output_height, reader, true)) goto fail;
    *w = c->output_width;
    *h = c->output_height;
    s->pixels = malloc((size_t)*w * *h * 4u);
    if (!s->pixels) goto fail;
    while (c->output_scanline < c->output_height) {
        JSAMPROW row = s->pixels + (size_t)c->output_scanline * *w * 4u;
        if (call_jpeg_read_scanlines(c, &row, 1) != 1) goto fail;
#ifndef JCS_EXTENSIONS
        for (int i = (int)*w - 1; i >= 0; i--) {
            uint8_t r = row[i*3], g = row[i*3+1], b = row[i*3+2];
            row[i*4] = b; row[i*4+1] = g; row[i*4+2] = r; row[i*4+3] = 255;
        }
#endif
    }
    if (!call_jpeg_finish_decompress(c)) goto fail;
    call_jpeg_destroy_decompress(c);
    uint8_t *pixels = s->pixels;
    free(s);
    return pixels;
fail:
    if (c->mem) call_jpeg_destroy_decompress(c);
    free(s->pixels);
    free(s);
    return NULL;
}
#undef LOAD
#define STR2(x) #x
#define STR(x) STR2(x)
static uint8_t *decode(SLICE(data), unsigned *w, unsigned *h, bool reader) {
    if (reader && !memcmp(data, "RIFF", 4) && !memcmp(data + 8, "WEBP", 4)) {
        // Optional system libwebp. Decode into a bounded client-owned buffer.
        void *webp = dlopen("libwebp.so.7", RTLD_LOCAL | RTLD_NOW);
        if (!webp) return NULL;
        int (*info)(const uint8_t *, size_t, int *, int *) = dlsym(webp, "WebPGetInfo");
        uint8_t *(*bgra)(const uint8_t *, size_t, uint8_t *, size_t, int) = dlsym(webp, "WebPDecodeBGRAInto");
        int x = 0, y = 0;
        uint8_t *out = NULL;
        if (info && bgra && info(data, data_len, &x, &y) && x > 0 && y > 0 &&
            bm_valid_dimensions((unsigned)x, (unsigned)y, true, false)) {
            *w = (unsigned)x;
            *h = (unsigned)y;
            size_t bytes = (size_t)x * y * 4;
            out = malloc(bytes);
            if (out && !bgra(data, data_len, out, bytes, x * 4)) { bm_free_image(out, *w, *h); out = NULL; }
            if (out) for (size_t i = 0; i < bytes; i += 4)
                for (int c = 0; c < 3; c++) out[i+c] = (uint8_t)((out[i+c] * out[i+3] + 127) / 255);
        }
        dlclose(webp);
        return out;
    }
    const char *name = data[0] == 0xff ? "libjpeg.so." STR(JPEG_LIB_VERSION) : "libpng16.so.16";
    // IJG version 80 is shipped as libjpeg.so.8, version 62 as .62.
#if JPEG_LIB_VERSION >= 80
    if (data[0] == 0xff) name = "libjpeg.so." STR(JPEG_LIB_VERSION_MAJOR);
#endif
    void *lib = dlopen(name, RTLD_LOCAL | RTLD_NOW);
    if (!lib) return NULL;
    uint8_t *out = data[0] == 0xff ? jpeg_pixels(lib, data, data_len, w, h, reader) :
                                      png_pixels(lib, data, data_len, w, h, reader);
    dlclose(lib);
    return out;
}
#endif

static int sample(int pos, int side, int span) {
    int value = (2 * pos + 1) * side * 128 / BM_FACE - 128 + (span - side) * 128;
    if (value < 0) return 0;
    return value > (span - 1) * 256 ? (span - 1) * 256 : value;
}

bool bm_decode_photo(SLICE(data), bool brand, uint8_t out[BM_FACE_BYTES]) {
    if (!data || !out || data_len < 12 || data_len > 131072 ||
        (memcmp(data, "\xff\xd8\xff", 3) && memcmp(data, "\x89PNG\r\n\x1a\n", 8))) return false;
    unsigned w = 0, h = 0;
    uint8_t *src = decode(data, data_len, &w, &h, false);
    if (!src) return false;
    bool visible = bm_crop_photo(src, w, h, brand, out);
    bm_free_image(src, w, h);
    return visible;
}

bool bm_crop_photo(const uint8_t *src, unsigned w, unsigned h, bool brand, uint8_t out[BM_FACE_BYTES]) {
    if (!src || !out || !w || !h || w > BM_IMAGE_EDGE || h > BM_IMAGE_EDGE) return false;
    int side = (int)(w < h ? w : h);
    int radius = brand ? 16 : BM_FACE / 2;
    unsigned opacity = 0;
    for (int y = 0; y < BM_FACE; y++) {
        int v = sample(y, side, (int)h), fy = v & 255;
        int row = v >> 8, other = row + 1 < (int)h ? row + 1 : row;
        for (int x = 0; x < BM_FACE; x++) {
            int u = sample(x, side, (int)w), fx = u & 255;
            int col = u >> 8, next = col + 1 < (int)w ? col + 1 : col;
            int dx = abs(2*x + 1 - BM_FACE) - BM_FACE + 2*radius;
            int dy = abs(2*y + 1 - BM_FACE) - BM_FACE + 2*radius;
            int d2 = (dx > 0 ? dx*dx : 0) + (dy > 0 ? dy*dy : 0);
            int alpha = 128 + (4*radius*radius - d2) * 32 / radius;
            alpha = alpha < 0 ? 0 : alpha > 256 ? 256 : alpha;
            uint8_t *p = out + (y * BM_FACE + x) * 4;
            for (int c = 0; c < 4; c++) {
                int a = src[4*(row*w+col)+c] * (256-fx) + src[4*(row*w+next)+c] * fx;
                int b = src[4*(other*w+col)+c] * (256-fx) + src[4*(other*w+next)+c] * fx;
                p[c] = (uint8_t)(((a * (256-fy) + b * fy + 32768) >> 16) * alpha >> 8);
            }
            opacity += p[3];
        }
    }
    return opacity > BM_FACE * BM_FACE;
}

static uint8_t *scaled_picture(SLICE(data), unsigned *w, unsigned *h, unsigned edge, unsigned budget) {
    if (!data || data_len < 12) return NULL;
    bool supported = !memcmp(data, "\xff\xd8\xff", 3) || !memcmp(data, "\x89PNG\r\n\x1a\n", 8);
#if defined(__APPLE__) || defined(_WIN32)
    supported |= !memcmp(data, "GIF87a", 6) || !memcmp(data, "GIF89a", 6);
#endif
#ifndef _WIN32
    supported |= !memcmp(data, "RIFF", 4) && !memcmp(data + 8, "WEBP", 4);
#endif
#ifdef __APPLE__
    supported |= !memcmp(data + 4, "ftypavif", 8);
#endif
    if (!supported) return NULL;
    unsigned src_w = 0, src_h = 0;
    uint8_t *src = decode(data, data_len, &src_w, &src_h, true);
    if (!src) return NULL;
    *w = src_w;
    *h = src_h;
    unsigned longer = *w > *h ? *w : *h;
    if (budget) {
        bm_fit_picture(w, h);
        if (*w * *h > budget) {
            // Fixed-point search avoids floating-point and keeps round-off
            // inside the available allowance even for very wide banners.
            unsigned lo = 0, hi = 65536;
            while (hi > lo + 1) {
                unsigned mid = (lo + hi) / 2;
                if (((*w * mid) >> 16) * ((*h * mid) >> 16) <= budget) lo = mid;
                else hi = mid;
            }
            *w = (*w * lo) >> 16;
            *h = (*h * lo) >> 16;
        }
    } else if (longer > edge) {
        *w = (*w * edge + longer / 2) / longer;
        *h = (*h * edge + longer / 2) / longer;
    }
    // Extremely narrow images are generally analytics or layout spacers.
    if (*w < 3 || *h < 3) { bm_free_image(src, src_w, src_h); return NULL; }
    if (*w == src_w && *h == src_h) return src;
    // Linux PNG's simplified API decodes into a full-size buffer. Reduce it
    // once on the worker, before transferring it to the native window.
    uint8_t *out = malloc((size_t)*w * *h * 4);
    if (out) for (unsigned y = 0; y < *h; ++y) {
        unsigned v = ((2*y + 1) * src_h * 128 / *h) - 128;
        unsigned top = v >> 8, bottom = top + (top + 1 < src_h), fy = v & 255;
        for (unsigned x = 0; x < *w; ++x) {
            unsigned u = ((2*x + 1) * src_w * 128 / *w) - 128;
            unsigned left = u >> 8, right = left + (left + 1 < src_w), fx = u & 255;
            for (int c = 0; c < 4; ++c) {
                unsigned a = src[4*(top*src_w+left)+c]*(256-fx) + src[4*(top*src_w+right)+c]*fx;
                unsigned b = src[4*(bottom*src_w+left)+c]*(256-fx) + src[4*(bottom*src_w+right)+c]*fx;
                out[4*(y * *w + x)+c] = (uint8_t)((a*(256-fy) + b*fy + 32768) >> 16);
            }
        }
    }
    bm_free_image(src, src_w, src_h);
    return out;
}

uint8_t *bm_decode_reader(SLICE(data), unsigned *w, unsigned *h, unsigned budget) {
    if (data_len > BM_IMAGE_BYTES || !budget || budget > BM_IMAGE_PIXELS) return NULL;
    return scaled_picture(data, data_len, w, h, BM_IMAGE_EDGE, budget);
}

uint8_t *bm_decode_picture(SLICE(data), unsigned *w, unsigned *h) {
    if (data_len > BM_IMAGE_BYTES) return NULL;
    return scaled_picture(data, data_len, w, h, BM_IMAGE_EDGE, 0);
}

uint8_t *bm_decode_file(SLICE(data), unsigned *w, unsigned *h, unsigned edge) {
    if (!data || data_len < 12 || data_len > 6u * 1024u * 1024u ||
        (edge != BM_IMAGE_EDGE && edge != BM_THUMB_EDGE)) return NULL;
#ifdef __APPLE__
    return bm_apple_file(data, data_len, w, h, edge);
#else
    return scaled_picture(data, data_len, w, h, edge, 0);
#endif
}
