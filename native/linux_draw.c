// XRender keeps the double buffer and glyph surfaces in the compositor.
// No per-frame CPU bitmap, GPU runtime, web view or animation timer.
#include "linux.h"
#include "pixels.h"
#include "emblem.h"
#include "fonts.h"
#include <dlfcn.h>
#ifdef BM_GZIP_FONTS
#include <sys/mman.h>
#include <unistd.h>
#include <zlib.h>
#endif

#define D desktop.display
#define S desktop.scale
static Picture corners[97], masks[sizeof(bitmaps)/sizeof(*bitmaps)][2];
static FT_Library library;
static int mask_size[sizeof(bitmaps)/sizeof(*bitmaps)][2];
static XftDraw *text_draw;
static XftFont *fallback[49];
static FcChar32 last_query[49];
static XRectangle clip;
static bool clipping;
static uint32_t last_ink;
static int last_alpha;
static Picture last_fill;

// Xft and its Fontconfig dependencies are used only for scripts outside
// Boltmail Sans and Geist Mono. Loading them on the first miss also keeps headless
// MCP sessions and the normal inbox independent of the system font cache.
#define FONT_API(X) \
    X(XftDrawDestroy) \
    X(XftDrawSetClip) \
    X(XftDrawSetClipRectangles) \
    X(XftCharExists) \
    X(XftFontClose) \
    X(FcCharSetCreate) \
    X(FcCharSetAddChar) \
    X(XftFontOpen) \
    X(FcCharSetDestroy) \
    X(XftTextExtents32) \
    X(XftDrawCreate) \
    X(XftDrawString32)
#define DECLARE(name) __typeof__(&name) name;
static struct { FONT_API(DECLARE) } system_fonts;
#undef DECLARE

static bool load_system_fonts(void) {
    static bool attempted, loaded;
    if (attempted) return loaded;
    attempted = true;
    void *lib = dlopen("libXft.so.2", RTLD_LOCAL | RTLD_NOW);
    if (!lib) return false;
#define RESOLVE(name) if (!(system_fonts.name = dlsym(lib, #name))) { dlclose(lib); return false; }
    FONT_API(RESOLVE)
#undef RESOLVE
    loaded = true;
    return true;
}
#undef FONT_API

static XRenderColor rgba(uint32_t rgb, unsigned alpha) {
    unsigned a = alpha * 257;
    return (XRenderColor){ ((rgb >> 16) & 255) * a / 255, ((rgb >> 8) & 255) * a / 255,
                          (rgb & 255) * a / 255, a };
}

static Picture solid(uint32_t color, int alpha) {
    if (!last_fill || last_ink != color || last_alpha != alpha) {
        if (last_fill) XRenderFreePicture(D, last_fill);
        XRenderColor tint = rgba(color, alpha);
        last_fill = XRenderCreateSolidFill(D, &tint);
        last_ink = color;
        last_alpha = alpha;
    }
    return last_fill;
}

static Picture rect_picture(const uint8_t *bytes, int w, int h, int channels) {
    const int depth = channels * 8;
    Pixmap map = XCreatePixmap(D, desktop.window, w, h, depth);
    XImage *image = XCreateImage(D, desktop.visual, depth, ZPixmap, 0,
        (char *)bytes, w, h, 8, w * channels);
    if (!image) { XFreePixmap(D, map); return None; }
    GC gc = XCreateGC(D, map, 0, NULL);
    XPutImage(D, map, gc, image, 0, 0, 0, 0, w, h);
    image->data = NULL;
    XDestroyImage(image);
    XFreeGC(D, gc);
    XRenderPictFormat *format = XRenderFindStandardFormat(D, channels == 1 ? PictStandardA8 : PictStandardARGB32);
    Picture result = XRenderCreatePicture(D, map, format, 0, NULL);
    XFreePixmap(D, map);
    return result;
}

static Picture picture(const uint8_t *bytes, int size, int channels) {
    return rect_picture(bytes, size, size, channels);
}

void bm_allocate(int width, int height) {
    if (desktop.pixels && width == desktop.width && height == desktop.height) return;
    if (text_draw) { system_fonts.XftDrawDestroy(text_draw); text_draw = NULL; }
    if (desktop.canvas) XRenderFreePicture(D, desktop.canvas);
    clipping = false;
    if (desktop.pixels) XFreePixmap(D, desktop.pixels);
    desktop.width = width;
    desktop.height = height;
    desktop.pixels = XCreatePixmap(D, desktop.window, width, height, desktop.depth);
    desktop.canvas = XRenderCreatePicture(D, desktop.pixels,
        XRenderFindVisualFormat(D, desktop.visual), 0, NULL);
    if (!desktop.gc) {
        XGCValues opts = {0};
        opts.graphics_exposures = False;
        desktop.gc = XCreateGC(D, desktop.pixels, GCGraphicsExposures, &opts);
    }
}

static Picture welcome[BM_ART_SURFACES];
static BMArtFrame art_frames[BM_ART_SURFACES];
static unsigned welcome_used;

int32_t bm_begin(int64_t dark, uint32_t color, int64_t opaque, int32_t intermediate) {
    (void)intermediate;
    welcome_used = 0;
    if (clipping) bm_clip(0, 0, -1, 0);
    int alpha = desktop.argb && !opaque ? (dark ? 214 : 235) : 255;
    XRenderColor ink = rgba(color, alpha);
    XRenderFillRectangle(D, PictOpSrc, desktop.canvas, &ink, 0, 0, desktop.width, desktop.height);
    return desktop.argb && !opaque;
}

void bm_end(void) {
    for (int i = 0; i < BM_ART_SURFACES; ++i) {
        if (welcome[i] && !(welcome_used & (1u << i))) {
            XRenderFreePicture(D, welcome[i]);
            welcome[i] = None;
        }
    }
    XCopyArea(D, desktop.pixels, desktop.window, desktop.gc, 0, 0, desktop.width, desktop.height, 0, 0);
    XFlush(D);
}

void bm_clip(int64_t x, int64_t y, int64_t w, int64_t h) {
    if (w < 0) {
        if (!clipping) return;
        clipping = false;
        XRenderPictureAttributes attrs = { .clip_mask = None };
        XRenderChangePicture(D, desktop.canvas, CPClipMask, &attrs);
        if (text_draw) system_fonts.XftDrawSetClip(text_draw, NULL);
        return;
    }
    clipping = true;
    clip = (XRectangle){ x * S, y * S, w * S, h * S };
    XRenderSetPictureClipRectangles(D, desktop.canvas, 0, 0, &clip, 1);
    if (text_draw) system_fonts.XftDrawSetClipRectangles(text_draw, 0, 0, &clip, 1);
}

static Picture disc(int radius) {
    if (corners[radius]) return corners[radius];
    int size = 2 * radius;
    uint8_t alpha[192 * 192];
    for (int j = 0; j < size; ++j) {
        for (int i = 0; i < size; ++i) {
            double x = i + .5 - radius, y = j + .5 - radius;
            double f = radius + .5 - bm_corner_sqrt(x*x + y*y);
            alpha[j * size + i] = f <= 0 ? 0 : f >= 1 ? 255 : (uint8_t)(255 * f + .5);
        }
    }
    return corners[radius] = picture(alpha, size, 1);
}

void bm_rect(int64_t x, int64_t y, int64_t w, int64_t h, int64_t r, uint32_t color, int64_t alpha) {
    if (w <= 0 || h <= 0 || !alpha) return;
    x *= S; y *= S; w *= S; h *= S; r *= S;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    if (r > 96) r = 96;
    XRenderColor ink = rgba(color, (unsigned)alpha);
    int op = alpha == 255 ? PictOpSrc : PictOpOver;
    if (r <= 0) { XRenderFillRectangle(D, op, desktop.canvas, &ink, x, y, w, h); return; }
    XRectangle pieces[3] = { {x + r, y, w - 2*r, h}, {x, y + r, r, h - 2*r}, {x+w-r, y+r, r, h - 2*r} };
    XRenderFillRectangles(D, op, desktop.canvas, &ink, pieces, 3);
    Picture mask = disc((int)r), source = solid(color, (int)alpha);
    for (int j = 0; j <= 1; j++) for (int i = 0; i <= 1; i++)
        XRenderComposite(D, PictOpOver, source, mask, desktop.canvas, 0, 0, i*r, j*r,
                         x + i*(w-r), y + j*(h-r), r, r);
}

// One server-side gradient for the center, two sides and four existing
// antialiased corner masks. No per-pixel uploads or intermediate pixmaps.
void bm_gradient(int64_t x, int64_t y, int64_t w, int64_t h, int64_t r, uint32_t top, uint32_t shoulder, uint32_t middle, uint32_t bottom) {
    if (w <= 0 || h <= 0) return;
    x *= S; y *= S; w *= S; h *= S; r *= S;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    if (r > 96) r = 96;
    if (r < 0) r = 0;
    XLinearGradient axis = {{0, 0}, {0, XDoubleToFixed(h)}};
    XFixed stops[] = {0, XDoubleToFixed(1.0 / 6), XDoubleToFixed(0.5), XDoubleToFixed(1)};
    XRenderColor colors[] = {rgba(top, 255), rgba(shoulder, 255), rgba(middle, 255), rgba(bottom, 255)};
    Picture source = XRenderCreateLinearGradient(D, &axis, stops, colors, 4);
    if (w > 2*r) XRenderComposite(D, PictOpSrc, source, None, desktop.canvas,
                                   0, 0, 0, 0, x+r, y, w-2*r, h);
    if (r) {
        Picture mask = disc((int)r);
        for (int i = 0; i < 2; ++i) {
            int side = x + i*(w-r);
            if (h > 2*r) XRenderComposite(D, PictOpSrc, source, None, desktop.canvas,
                                           0, r, 0, 0, side, y+r, r, h-2*r);
            for (int j = 0; j < 2; ++j)
                XRenderComposite(D, PictOpOver, source, mask, desktop.canvas,
                                 0, j*(h-r), i*r, j*r, side, y+j*(h-r), r, r);
        }
    }
    XRenderFreePicture(D, source);
}

#include "photo.h"
typedef Picture PhotoSurface;
static PhotoSurface photo_create(Bytes bytes) {
    Picture src = picture(bytes, BM_FACE, 4);
    if (src) XRenderSetPictureFilter(D, src, FilterBilinear, NULL, 0);
    return src;
}
static void photo_release(PhotoSurface image) { XRenderFreePicture(D, image); }
static void paint_art(Picture image, BMArtFrame frame, int side, int64_t x, int64_t y, int64_t size) {
    size *= S;
    XFixed k = XDoubleToFixed((double)side / size);
    XTransform transform = {{{k,0,XDoubleToFixed(-frame.x)}, {0,k,XDoubleToFixed(-frame.y)}, {0,0,XDoubleToFixed(1)}}};
    XRenderSetPictureTransform(D, image, &transform);
    int left = frame.x * size / side, top = frame.y * size / side;
    int right = ((frame.x + frame.w) * size + side - 1) / side;
    int bottom = ((frame.y + frame.h) * size + side - 1) / side;
    XRenderComposite(D, PictOpOver, image, None, desktop.canvas, left, top, 0, 0,
                     x*S + left, y*S + top, right - left, bottom - top);
}
static void paint_square(Picture image, int side, int64_t x, int64_t y, int64_t size) {
    paint_art(image, (BMArtFrame){0, 0, side, side}, side, x, y, size);
}
static Picture welcome_picture(int index) {
    if (!welcome[index]) {
        BMArtFrame *frame = &art_frames[index];
        uint8_t *pixels = bm_art_texture(index, frame);
        if (!pixels) return None;
        welcome[index] = rect_picture(pixels, frame->w, frame->h, 4);
        free(pixels);
        if (!welcome[index]) return None;
        XRenderSetPictureFilter(D, welcome[index], FilterBilinear, NULL, 0);
    }
    welcome_used |= 1u << index;
    return welcome[index];
}

static void photo_paint(PhotoSurface image, int32_t key, int64_t x, int64_t y, int64_t size) {
    (void)key;
    paint_square(image, BM_FACE, x, y, size);
}
#include "photo_cache.h"

static PhotoSurface picture_create(uint8_t *data, unsigned w, unsigned h) {
    Picture src = rect_picture(data, (int)w, (int)h, 4);
    bm_free_image(data, w, h);
    if (src) XRenderSetPictureFilter(D, src, FilterBilinear, NULL, 0);
    return src;
}
static void picture_release(PhotoSurface image, unsigned w, unsigned h) {
    (void)w; (void)h;
    photo_release(image);
}
static void picture_paint(PhotoSurface image, int32_t slot, unsigned sw, unsigned sh,
                          int64_t x, int64_t y, int64_t w, int64_t h) {
    (void)slot;
    XFixed sx = XDoubleToFixed((double)sw / (w*S)), sy = XDoubleToFixed((double)sh / (h*S));
    XTransform transform = {{{sx,0,0},{0,sy,0},{0,0,XDoubleToFixed(1)}}};
    XRenderSetPictureTransform(D, image, &transform);
    XRenderComposite(D, PictOpOver, image, None, desktop.canvas, 0, 0, 0, 0, x*S, y*S, w*S, h*S);
}
#include "picture_cache.h"

void bm_icon(SLICE(name), int64_t x, int64_t y, int64_t size, uint32_t color, double cosine, double sine) {
    int index = bm_welcome_art(name, name_len);
    if (index >= 0) {
        if (size < 1) return;
        Picture src = welcome_picture(index);
        if (src) paint_art(src, art_frames[index], bm_art_size(index), x, y, size);
        return;
    }
    const Bitmap *b = bm_bitmap(name, name_len);
    if (!b || size < 1) return;
    size *= S;
    bool rotated = cosine != 1 || sine != 0;
    int high = rotated || size > b->size;
    int original = b->size * (1 + high);
    Picture *slot = &masks[b - bitmaps][high];
    int *last_size = &mask_size[b - bitmaps][high];
    if (!*slot) {
        uint8_t bytes[BM_ICON_CAPACITY];
        if (!bm_unpack(b, high, bytes, sizeof bytes)) return;
        *slot = picture(bytes, original, b->channels);
        *last_size = original;
        XRenderSetPictureFilter(D, *slot, FilterBilinear, NULL, 0);
    }
    Picture pix = *slot;
    if (rotated || *last_size != size) {
        // XRender maps destination pixel centers back to the source bitmap.
        double k = (double)original / size, a = k * cosine, bsin = k * sine;
        XTransform transform = {{
            {XDoubleToFixed(a), XDoubleToFixed(bsin), XDoubleToFixed((original - size*(a+bsin))/2)},
            {XDoubleToFixed(-bsin), XDoubleToFixed(a), XDoubleToFixed((original - size*(a-bsin))/2)},
            {0, 0, XDoubleToFixed(1)}
        }};
        XRenderSetPictureTransform(D, pix, &transform);
        *last_size = rotated ? 0 : (int)size;
    }
    Picture src = b->channels == 1 ? solid(color, 255) : pix;
    XRenderComposite(D, PictOpOver, src, b->channels == 1 ? pix : None,
                     desktop.canvas, 0, 0, 0, 0, x*S, y*S, size, size);
}

// An outline is shared by all sizes of one weight. Only a cache miss touches
// the mutable FreeType size. The server stores each raster at its own size,
// and the client retains one byte per advance, including zero-width marks.
typedef struct {
    FT_Face outline;
#ifdef BM_GZIP_FONTS
    uint8_t *bytes;
#endif
    unsigned short latin[256];
    int pixels;
} Outline;

typedef struct {
    Outline *source;
    GlyphSet set;
    uint8_t *advances;
    int size, baseline;
} Face;

static Outline outlines[BM_FONT_SLOTS];
static Face faces[49][BM_FONT_SLOTS];
#include "linux_fonts.h"

static int activate(Face *font) {
    Outline *source = font->source;
    int pixels = font->size * (D ? S : 1);
    if (source->pixels == pixels) return 1;
    if (FT_Set_Pixel_Sizes(source->outline, 0, pixels)) return 0;
    source->pixels = pixels;
    return 1;
}

static bool load_outline(Outline *source, BMFont font) {
#ifdef BM_GZIP_FONTS
    // Only the four built-in files are accepted here. The gzip trailer
    // stores the original byte count in little-endian order. Verify both
    // that and the CRC before giving a face to FreeType.
    if (font.length < 18 || font.length > 512 * 1024) return false;
    Bytes end = font.bytes + font.length - 4;
    uint32_t length = end[0] | (uint32_t)end[1] << 8 | (uint32_t)end[2] << 16 | (uint32_t)end[3] << 24;
    if (!length || length > 512 * 1024) return false;
    uint8_t *bytes = malloc(length);
    if (!bytes) return false;
    z_stream gz = {.next_in = (Bytef *)font.bytes, .avail_in = (uInt)font.length,
                   .next_out = bytes, .avail_out = length};
    if (inflateInit2(&gz, MAX_WBITS + 16) != Z_OK) { free(bytes); return false; }
    int status = inflate(&gz, Z_FINISH);
    inflateEnd(&gz);
    if (status != Z_STREAM_END || gz.total_out != length || gz.avail_in ||
            FT_New_Memory_Face(library, bytes, length, 0, &source->outline)) {
        free(bytes);
        return false;
    }
    source->bytes = bytes;
    bm_retire_source(font.bytes, font.length);
    return true;
#else
    return !FT_New_Memory_Face(library, font.bytes, (FT_Long)font.length, 0, &source->outline);
#endif
}

static Face *face(int size, int weight) {
    if (size > 48 || size < 1) size = 14;
    int style = bm_face_slot(weight, bm_font_roles);
    Face *f = &faces[size][style];
    if (f->advances && (!D || f->set)) return f;
    // A measurement before opening the window uses the same FreeType
    // metrics, with no X server glyph cache. Rebuild at the display scale.
    free(f->advances);
    f->advances = NULL;
    if (!library && FT_Init_FreeType(&library)) return NULL;
    Outline *source = &outlines[style];
    if (!source->outline) {
        if (style < BM_FONT_COUNT) {
            if (!load_outline(source, bm_fonts[style])) return NULL;
            set_outline(source, source->outline);
        } else {
            int role = (style - BM_FONT_COUNT) / BM_VARIANTS;
            FT_Face ft = family_outline(selected_family[role], style - bm_first_face(role));
            if (ft) set_outline(source, ft);
            else source = &outlines[bm_first_face(role)];
        }
    }
    f->source = source;
    f->size = size;
    if (!activate(f)) return NULL;
    FT_Size_Metrics m = source->outline->size->metrics;
    f->baseline = (int)((m.ascender + m.descender + 64) / 128);
    f->advances = calloc(source->outline->num_glyphs, 1);
    if (!f->advances) return NULL;
    if (D) f->set = XRenderCreateGlyphSet(D, XRenderFindStandardFormat(D, PictStandardA8));
    return f;
}

static int rasterize(Face *f, unsigned short index) {
    FT_Face ft = f->source->outline;
    if (!activate(f) || FT_Load_Glyph(ft, index, FT_LOAD_RENDER | FT_LOAD_TARGET_LIGHT)) return -1;
    FT_GlyphSlot slot = ft->glyph;
    FT_Bitmap bitmap = slot->bitmap;
    unsigned stride = (bitmap.width + 3u) & ~3u;
    int advance = (int)((slot->advance.x + 32) >> 6);
    if (advance < 0 || advance >= 255 || stride > 192 || bitmap.rows > 192 ||
        bitmap.pixel_mode != FT_PIXEL_MODE_GRAY || bitmap.pitch < (int)bitmap.width) return -1;
    if (!D) {
        f->advances[index] = (uint8_t)(advance + 1);
        return advance;
    }
    uint8_t bits[192 * 192];
    for (unsigned row = 0; row < bitmap.rows && stride; ++row) {
        uint8_t *dest = bits + row * stride;
        memcpy(dest, bitmap.buffer + row * bitmap.pitch, bitmap.width);
        memset(dest + bitmap.width, 0, stride - bitmap.width);
    }
    Glyph glyph = index;
    XGlyphInfo metrics = {bitmap.width, bitmap.rows, -slot->bitmap_left, slot->bitmap_top, advance, 0};
    XRenderAddGlyphs(D, f->set, &glyph, &metrics, 1, (const char *)bits, stride * bitmap.rows);
    f->advances[index] = (uint8_t)(advance + 1);
    return advance;
}

// Only ask Fontconfig about characters absent from the bundled typefaces.
static int other_glyph(int size, FcChar32 scalar, int x, int y, const XftColor *ink) {
    if (!D || !load_system_fonts()) return 0;
    XftFont **other = &fallback[size];
    if ((!*other || !system_fonts.XftCharExists(D, *other, scalar)) && last_query[size] != scalar) {
        last_query[size] = scalar;
        if (*other) system_fonts.XftFontClose(D, *other);
        FcCharSet *set = system_fonts.FcCharSetCreate();
        system_fonts.FcCharSetAddChar(set, scalar);
        *other = system_fonts.XftFontOpen(D, desktop.screen, FC_CHARSET, FcTypeCharSet, set,
            FC_PIXEL_SIZE, FcTypeDouble, (double)(size*S), FC_SCALABLE, FcTypeBool, FcTrue, NULL);
        system_fonts.FcCharSetDestroy(set);
    }
    if (!*other) return 0;
    XGlyphInfo info;
    system_fonts.XftTextExtents32(D, *other, &scalar, 1, &info);
    if (ink) {
        if (!text_draw) {
            text_draw = system_fonts.XftDrawCreate(D, desktop.pixels, desktop.visual, desktop.colors);
            if (text_draw && clipping) system_fonts.XftDrawSetClipRectangles(text_draw, 0, 0, &clip, 1);
        }
        if (text_draw) system_fonts.XftDrawString32(text_draw, ink, *other, x, y, &scalar, 1);
    }
    return info.xOff;
}

static inline int glyph_advance(Face *f, FcChar32 scalar, unsigned short *index) {
    *index = scalar < 256 ? f->source->latin[scalar] : FT_Get_Char_Index(f->source->outline, scalar);
    if (!*index) return -1;
    int advance = (int)f->advances[*index] - 1;
    return advance < 0 ? rasterize(f, *index) : advance;
}

static int width(Face *f, const uint8_t *s, int n, const XftColor *ink, int x, int y) {
    if (!f) return 0;
    unsigned short run[240];
    Face *active = f, *base = NULL;
    int w = 0, origin = x, used = 0;
    for (int i = 0; i < n;) {
        FcChar32 scalar = s[i];
        if (scalar < 128) ++i;
        else {
            // Blood strings are valid UTF-8. Also bound the last truncated run.
            int length = scalar < 0xe0 ? 2 : scalar < 0xf0 ? 3 : 4;
            if (length > n - i) break;
            scalar &= 0x7f >> length;
            ++i;
            for (int j = 1; j < length; ++j) scalar = scalar << 6 | (s[i++] & 63);
        }
        unsigned short index;
        Face *chosen = f;
        int advance = glyph_advance(f, scalar, &index);
        // Specialist fonts can lack even Latin letters. Group consecutive
        // misses into a bundled run before falling back to per-character Xft.
        if (advance < 0 && f->source >= outlines + BM_FONT_COUNT) {
            static const int weights[] = {400, 500, 600};
            int variant = (f->source - outlines - BM_FONT_COUNT) % BM_VARIANTS;
            if (!base) base = face(f->size, (BM_ROLES << 12) | weights[variant]);
            if (base) { chosen = base; advance = glyph_advance(base, scalar, &index); }
        }
        if (used && (advance < 0 || chosen != active || used == 240)) {
            XRenderCompositeString16(D, PictOpOver, solid(ink->pixel & 0xffffff, 255), desktop.canvas,
                NULL, active->set, 0, 0, origin, y + active->baseline - f->baseline, run, used);
            used = 0;
            origin = x + w;
        }
        if (advance >= 0) {
            if (ink) { active = chosen; run[used++] = index; }
            w += advance;
        }
        if (advance < 0) {
            w += other_glyph(f->size, scalar, x + w, y, ink);
            origin = x + w;
        }
    }
    if (used) XRenderCompositeString16(D, PictOpOver, solid(ink->pixel & 0xffffff, 255), desktop.canvas,
        NULL, active->set, 0, 0, origin, y + active->baseline - f->baseline, run, used);
    return w;
}

int64_t bm_measure(SLICE(text), int64_t size, int64_t weight) {
    if (!text_len) return 0;
    Face *f = face(size, weight);
    int scale = D ? S : 1;
    return (width(f, text, (int)text_len, NULL, 0, 0) + scale - 1) / scale;
}

void bm_text(SLICE(text), int64_t x, int64_t y, int64_t w, int64_t size, int64_t weight, uint32_t color, int64_t align) {
    if (w <= 0 || !text_len) return;
    x *= S; y *= S; w *= S;
    Face *f = face(size, weight);
    if (!f) return;
    XftColor tint = { .pixel = color | 0xff000000, .color = rgba(color, 255) };
    int n = (int)text_len;
    bool clipped = false;
    if (n > 2048) { n = 2048; while (n && (text[n] & 192) == 128) --n; clipped = true; }
    int length = width(f, text, n, NULL, 0, 0);
    const uint8_t dots[] = "…";
    if (length > w || clipped) {
        clipped = true;
        int tail = width(f, dots, 3, NULL, 0, 0);
        if (tail > w) return;
        int lo = 0, hi = n;
        while (lo < hi) {
            int m = (lo + hi + 1) / 2;
            int edge = m;
            while (edge < n && (text[edge] & 192) == 128) ++edge;
            if (width(f, text, edge, NULL, 0, 0) + tail <= w) lo = edge;
            else hi = m - 1;
        }
        n = lo;
        length = width(f, text, n, NULL, 0, 0) + tail;
    }
    if (align == 1) x += (w - length) / 2;
    if (align == 2) x += w - length;
    int baseline = (int)y + f->baseline;
    int dx = width(f, text, n, &tint, (int)x, baseline);
    if (clipped) width(f, dots, 3, &tint, (int)x + dx, baseline);
}

int32_t bm_glass(int64_t x, int64_t y, int64_t w, int64_t h, int64_t r) {
    (void)x; (void)y; (void)w; (void)h; (void)r;
    return 0; // Use the shared contrast-aware surface on X11.
}
void bm_seal(void) {}

void bm_dispose_fonts(void) {
    if (text_draw) system_fonts.XftDrawDestroy(text_draw);
    for (int s = 0; s <= 48; ++s) {
        for (int i = 0; i < BM_FONT_SLOTS; ++i) free(faces[s][i].advances);
        if (fallback[s]) system_fonts.XftFontClose(D, fallback[s]);
    }
}

void bm_dispose_outlines(void) {
    for (int i = 0; i < BM_FONT_SLOTS; ++i) {
        if (outlines[i].outline) FT_Done_Face(outlines[i].outline);
#ifdef BM_GZIP_FONTS
        free(outlines[i].bytes);
#endif
    }
    if (library) FT_Done_FreeType(library);
}
