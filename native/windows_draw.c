// An event-driven 32-bit DIB is the only full-size surface. The narrow
// grayscale scratch strip preserves premultiplied alpha under native text.
#include "win_host.h"
#include "pixels.h"
#include "emblem.h"
#include "fonts.h"
#include <math.h>

typedef struct {
    HDC dc;
    HBITMAP image;
    HGDIOBJ original;
    uint32_t *pixels;
    int w, h;
} Buffer;
static Buffer canvas, strip;
// Text is laid out on a grid four times finer than the screen, then averaged
// across each pixel. Letters keep their true spacing at every display scale.
enum { FINE = 4, SYSTEM_FACE = BM_FONT_SLOTS, FACES = BM_FONT_SLOTS + BM_VARIANTS };
static uint8_t *welcome[BM_ART_SURFACES];
static BMArtFrame art_frames[BM_ART_SURFACES];
static unsigned welcome_used;
static RECT clip;
static HFONT fonts[49][FACES];
static wchar_t selected_family[BM_ROLES][LF_FACESIZE];
static HANDLE resources[BM_FONT_COUNT];
static int font_dpi;

static int lesser(int a, int b) { return a < b ? a : b; }
static int greater(int a, int b) { return a > b ? a : b; }
static int bound(int n, int low, int high) { return greater(low, lesser(n, high)); }

static void release(Buffer *b) {
    if (b->dc && b->original) SelectObject(b->dc, b->original);
    if (b->image) DeleteObject(b->image);
    if (b->dc) DeleteDC(b->dc);
    *b = (Buffer){0};
}

static bool allocate(Buffer *b, int w, int h) {
    if (b->w == w && b->h == h && b->pixels) return true;
    if (w < 1 || h < 1 || w > 32768 || h > 32768 || (int64_t)w * h > 67108864) return false;
    release(b);
    BITMAPINFO info = {0};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    b->dc = CreateCompatibleDC(NULL);
    if (!b->dc) return false;
    b->image = CreateDIBSection(b->dc, &info, DIB_RGB_COLORS, (void **)&b->pixels, NULL, 0);
    if (!b->image) { release(b); return false; }
    b->original = SelectObject(b->dc, b->image);
    b->w = w; b->h = h;
    SetBkMode(b->dc, TRANSPARENT);
    SetTextColor(b->dc, RGB(255,255,255));
    return true;
}

typedef struct { BMFamilySink add; const wchar_t *match; bool found; } FamilyQuery;

static int CALLBACK family_entry(const LOGFONTW *font, const TEXTMETRICW *m, DWORD type, LPARAM param) {
    (void)m; (void)type;
    FamilyQuery *q = (FamilyQuery *)param;
    const wchar_t *name = font->lfFaceName;
    if (!*name || *name == L'@') return 1; // Skip vertical aliases.
    if (q->match) {
        q->found = CompareStringOrdinal(name, -1, q->match, -1, TRUE) == CSTR_EQUAL;
        return !q->found;
    }
    char utf8[LF_FACESIZE * 4 + 1];
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, name, -1, utf8, sizeof(utf8), NULL, NULL))
        q->add(utf8);
    return 1;
}

static bool enumerate(FamilyQuery *q) {
    LOGFONTW query = {.lfCharSet = DEFAULT_CHARSET};
    if (q->match) lstrcpynW(query.lfFaceName, q->match, LF_FACESIZE);
    HDC dc = GetDC(NULL);
    if (!dc) return false;
    EnumFontFamiliesExW(dc, &query, family_entry, (LPARAM)q, 0);
    ReleaseDC(NULL, dc);
    return q->found;
}

void bm_installed_families(BMFamilySink add) {
    FamilyQuery q = {.add = add};
    enumerate(&q);
}

bool bm_set_family(int role, const char *name) {
    for (int i = 0; i < 49; ++i) for (int j = 0; j < BM_VARIANTS; ++j) {
        HFONT *face = &fonts[i][bm_first_face(role) + j];
        if (*face) DeleteObject(*face);
        *face = NULL;
    }
    if (!name) return true;
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, name, -1, selected_family[role], LF_FACESIZE)) return false;
    FamilyQuery q = {.match = selected_family[role]};
    return enumerate(&q);
}

static void clear_fonts(void) {
    for (size_t i = 0; i < 49; ++i) for (int j = 0; j < FACES; ++j) {
        if (fonts[i][j]) DeleteObject(fonts[i][j]);
        fonts[i][j] = NULL;
    }
}

void bm_free_drawing(void) {
    for (int i = 0; i < BM_ART_SURFACES; ++i) {
        free(welcome[i]);
        welcome[i] = NULL;
    }
    release(&canvas);
    release(&strip);
    clear_fonts();
    for (int i = 0; i < BM_FONT_COUNT; ++i) {
        if (resources[i]) RemoveFontMemResourceEx(resources[i]);
        resources[i] = NULL;
    }
}

static int face_index(int weight) {
    int style = bm_style(weight & 4095), role = weight >> 12;
    if (style == BM_MONO) return style;
    if ((unsigned)role < BM_ROLES && bm_font_roles[role] == BM_SYSTEM) return SYSTEM_FACE + style;
    return bm_face_slot(weight, bm_font_roles);
}

// Windows 11 has separate cuts for text and headings. Older systems have
// one Segoe UI, with the same regular and semibold weights.
static HFONT system_face(int size, int style) {
    static int modern = -1;
    if (modern < 0) {
        FamilyQuery q = {.match = L"Segoe UI Variable Text"};
        modern = enumerate(&q);
    }
    const bool strong = style == BM_SEMIBOLD, heading = size >= 20;
    const wchar_t *name = !modern ? strong ? L"Segoe UI Semibold" : L"Segoe UI" :
        heading ? strong ? L"Segoe UI Variable Display Semib" : L"Segoe UI Variable Display" :
        strong ? L"Segoe UI Variable Text Semibold" : L"Segoe UI Variable Text";
    return CreateFontW(-px(size) * FINE, 0, 0, 0, strong ? 600 : 400, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, name);
}

static HFONT face(int size, int weight) {
    if (font_dpi != bm_dpi) { clear_fonts(); font_dpi = bm_dpi; }
    int style = face_index(weight);
    const wchar_t *names[] = {L"Boltmail Sans", L"Boltmail Sans Medium", L"Boltmail Sans SemiBold", L"Geist Mono"};
    const int weights[] = {400, 500, 600, 400};
    size = bound(size, 1, 48);
    HFONT *f = &fonts[size][style];
    if (style >= SYSTEM_FACE) {
        if (!*f) *f = system_face(size, style - SYSTEM_FACE);
        return *f;
    }
    if (!*f && style >= BM_FONT_COUNT) {
        int role = (style - BM_FONT_COUNT) / BM_VARIANTS;
        int variant = style - bm_first_face(role);
        *f = CreateFontW(-px(size) * FINE, 0, 0, 0, weights[variant], FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, selected_family[role]);
        return *f;
    }
    if (!*f) {
        if (!resources[style]) {
            DWORD count = 0;
            resources[style] = AddFontMemResourceEx((void *)bm_fonts[style].bytes,
                                                     (DWORD)bm_fonts[style].length, NULL, &count);
        }
        *f = CreateFontW(-px(size) * FINE, 0, 0, 0, weights[style], FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS,
            resources[style] ? names[style] : style == BM_MONO ? L"Consolas" : L"Segoe UI");
    }
    return *f;
}

static uint32_t times(uint32_t c, unsigned value) {
    uint32_t rb = ((c & 0xff00ffu) * value) >> 8;
    uint32_t ag = ((c >> 8) & 0xff00ffu) * value;
    return (rb & 0xff00ffu) | (ag & 0xff00ff00u);
}

static uint32_t mix(uint32_t a, uint32_t b, unsigned t) {
    return times(a, 256 - t) + times(b, t);
}

static uint32_t over(uint32_t dst, uint32_t rgb, unsigned alpha) {
    if (alpha >= 255) return 0xff000000u | rgb;
    if (!alpha) return dst;
    uint32_t factor = alpha + (alpha >> 7);
    uint32_t src = rgb | 0xff000000u;
    uint32_t rb = ((src & 0xff00ffu) * factor + (dst & 0xff00ffu) * (256-factor)) >> 8;
    uint32_t ag = ((src >> 8) & 0xff00ffu) * factor + ((dst >> 8) & 0xff00ffu) * (256-factor);
    return (rb & 0xff00ffu) | (ag & 0xff00ff00u);
}

static void fill(uint32_t *row, int n, uint32_t color) {
    for (int i = 0; i < n; ++i) row[i] = color;
}

int32_t bm_begin(int64_t dark, uint32_t color, int64_t opaque, int32_t intermediate) {
    (void)intermediate;
    welcome_used = 0;
    RECT area;
    GetClientRect(bm_hwnd, &area);
    bm_backdrop(dark != 0, opaque != 0 || bm_contrast);
    if (!allocate(&canvas, area.right, area.bottom)) { clip = (RECT){0}; return 0; }
    clip = area;
    uint32_t bg = over(0, color, bm_mica ? (dark ? 214 : 226) : 255);
    fill(canvas.pixels, canvas.w * canvas.h, bg);
    return bm_mica;
}

void bm_blit(HDC dc) {
    if (canvas.pixels) BitBlt(dc, 0, 0, canvas.w, canvas.h, canvas.dc, 0, 0, SRCCOPY);
}

void bm_end(void) {
    for (int i = 0; i < BM_ART_SURFACES; ++i) {
        if (welcome[i] && !(welcome_used & (1u << i))) {
            free(welcome[i]);
            welcome[i] = NULL;
        }
    }
    HDC dc = GetDC(bm_hwnd);
    if (dc) {
        bm_blit(dc);
        ReleaseDC(bm_hwnd, dc);
    }
    GdiFlush();
}

void bm_clip(int64_t x, int64_t y, int64_t w, int64_t h) {
    RECT full = {0, 0, canvas.w, canvas.h};
    if (w < 0) { clip = full; return; }
    RECT r = {px(x), px(y), px(x+w), px(y+h)};
    IntersectRect(&clip, &r, &full);
}

static void paint_rect(int64_t x, int64_t y, int64_t w, int64_t h, int64_t radius,
                       uint32_t start_color, uint32_t shoulder, uint32_t middle_color, uint32_t end_color, int64_t alpha) {
    if (!canvas.pixels || alpha <= 0 || w <= 0 || h <= 0) return;
    int l = px(x), t = px(y), r = px(x + w), b = px(y + h);
    int left = greater(l, clip.left), top = greater(t, clip.top);
    int right = lesser(r, clip.right), bottom = lesser(b, clip.bottom);
    if (right <= left || bottom <= top) return;
    int rad = lesser(px(radius), lesser(r - l, b - t) / 2);
    for (int j = top; j < bottom; j++) {
        // Evaluate the gradient at the center of each physical scanline,
        // keeping the fast solid fill and the same antialiased edges.
        uint32_t rgb = start_color;
        if (start_color != end_color || start_color != middle_color || start_color != shoulder) {
            unsigned pos = (unsigned)((2 * (j - t) + 1) * 768 / (b - t));
            if (pos < 256) rgb = mix(start_color, shoulder, pos);
            else if (pos < 768) rgb = mix(shoulder, middle_color, (pos - 256) / 2);
            else rgb = mix(middle_color, end_color, (pos - 768) / 3);
        }
        uint32_t *line = canvas.pixels + j * canvas.w;
        int range = lesser(j - t, b - 1 - j);
        int start = left, last = right;
        if (rad > 0 && range < rad) {
            double dy = rad - range - .5;
            double offset = rad - sqrt((double)rad * rad - dy * dy);
            int whole = (int)offset;
            unsigned edge = (unsigned)((1.0 - (offset - whole)) * (double)alpha + .5);
            int a = l + whole, z = r - 1 - whole;
            if (a >= left && a < right) line[a] = over(line[a], rgb, edge);
            if (z > a && z >= left && z < right) line[z] = over(line[z], rgb, edge);
            start = greater(start, a + 1);
            last = lesser(last, z);
        }
        if (last <= start) continue;
        if (alpha == 255) fill(line + start, last - start, rgb | 0xff000000u);
        else for (int i = start; i < last; i++) line[i] = over(line[i], rgb, (unsigned)alpha);
    }
}

void bm_rect(int64_t x, int64_t y, int64_t w, int64_t h, int64_t radius, uint32_t rgb, int64_t alpha) {
    paint_rect(x, y, w, h, radius, rgb, rgb, rgb, rgb, alpha);
}

void bm_gradient(int64_t x, int64_t y, int64_t w, int64_t h, int64_t radius, uint32_t top, uint32_t shoulder, uint32_t middle, uint32_t bottom) {
    paint_rect(x, y, w, h, radius, top, shoulder, middle, bottom, 255);
}

static uint32_t texel(const uint8_t *src, int channels, int w, int h, int x, int y) {
    int pos = bound(y, 0, h - 1) * w + bound(x, 0, w - 1);
    if (channels == 1) return src[pos];
    uint32_t color;
    memcpy(&color, src + 4 * pos, sizeof(color));
    return color;
}

static void paint_bitmap(Bytes src, int c, int k, int h, int l, int t, int n, int rows,
                         uint32_t color, double cosine, double sine, const BMArtFrame *frame) {
    if (!canvas.pixels || n <= 0 || rows <= 0) return;
    bool rotated = cosine != 1 || sine != 0;
    int mid = (k - 1) * 128;
    int x0 = greater(l, clip.left), x1 = lesser(l+n, clip.right);
    int y0 = greater(t, clip.top), y1 = lesser(t+rows, clip.bottom);
    int dx = 0, dy = 0, sw = k, sh = h;
    if (frame) {
        sw = frame->w;
        sh = frame->h;
        dx = frame->x * 256;
        dy = frame->y * 256;
        x0 = greater(x0, l + frame->x * n / k);
        y0 = greater(y0, t + frame->y * rows / h);
        x1 = lesser(x1, l + ((frame->x + sw) * n + k - 1) / k);
        y1 = lesser(y1, t + ((frame->y + sh) * rows + h - 1) / h);
    }
    for (int j = y0; j < y1; ++j) {
        int row = (int)(((j-t) * 256LL + 128) * h / rows) - 128 - dy;
        for (int i = x0; i < x1; ++i) {
            int u = (int)(((i-l) * 256LL + 128) * k / n) - 128 - dx;
            int v = row;
            if (rotated) {
                int rx = u - mid, ry = v - mid;
                u = mid + (int)(cosine * rx + sine * ry);
                v = mid + (int)(cosine * ry - sine * rx);
            }
            int x0 = u >> 8, y0 = v >> 8;
            uint32_t a = mix(texel(src,c,sw,sh,x0,y0), texel(src,c,sw,sh,x0+1,y0), u & 255);
            uint32_t z = mix(texel(src,c,sw,sh,x0,y0+1), texel(src,c,sw,sh,x0+1,y0+1), u & 255);
            uint32_t value = mix(a, z, v & 255);
            uint32_t *out = canvas.pixels + j * canvas.w + i;
            if (c == 1) *out = over(*out, color, value & 255);
            else {
                unsigned alpha = value >> 24;
                *out = value + times(*out, 256 - alpha - (alpha >> 7));
            }
        }
    }
}

static void paint_pixels(Bytes src, int c, int k, int l, int t, int n, uint32_t color, double cosine, double sine) {
    paint_bitmap(src, c, k, k, l, t, n, n, color, cosine, sine, NULL);
}

void bm_icon(SLICE(name), int64_t x, int64_t y, int64_t size, uint32_t color, double cosine, double sine) {
    int index = bm_welcome_art(name, name_len);
    if (index >= 0) {
        if (!welcome[index]) welcome[index] = bm_art_texture(index, &art_frames[index]);
        if (!welcome[index]) return;
        welcome_used |= 1u << index;
        int side = bm_art_size(index);
        paint_bitmap(welcome[index], 4, side, side, px(x), px(y), px(size), px(size), 0, 1, 0,
                     &art_frames[index]);
        return;
    }
    const Bitmap *b = bm_bitmap(name, name_len);
    if (!b) return;
    int n = px(size);
    bool high = n > b->size || cosine != 1 || sine != 0;
    uint8_t src[BM_ICON_CAPACITY];
    if (!bm_unpack(b, high, src, sizeof src)) return;
    paint_pixels(src, b->channels, b->size * (1 + high), px(x), px(y), n, color, cosine, sine);
}

#include "photo.h"
typedef uint8_t *PhotoSurface;
static PhotoSurface photo_create(Bytes bytes) {
    uint8_t *copy = malloc(BM_FACE_BYTES);
    if (copy) memcpy(copy, bytes, BM_FACE_BYTES);
    return copy;
}
static void photo_release(PhotoSurface pixels) { wipe((char *)pixels, BM_FACE_BYTES); free(pixels); }
static void photo_paint(PhotoSurface pixels, int32_t key, int64_t x, int64_t y, int64_t size) {
    (void)key;
    paint_pixels(pixels, 4, BM_FACE, px(x), px(y), px(size), 0, 1, 0);
}
#include "photo_cache.h"
static PhotoSurface picture_create(uint8_t *pixels, unsigned w, unsigned h) {
    (void)w; (void)h;
    return pixels;
}
static void picture_release(PhotoSurface pixels, unsigned w, unsigned h) { bm_free_image(pixels, w, h); }
static void picture_paint(PhotoSurface pixels, int32_t slot, unsigned sw, unsigned sh,
                          int64_t x, int64_t y, int64_t w, int64_t h) {
    (void)slot;
    paint_bitmap(pixels, 4, (int)sw, (int)sh, px(x), px(y), px(w), px(h), 0, 1, 0, NULL);
}
#include "picture_cache.h"

static wchar_t *convert(SLICE(text), wchar_t *small, int *length) {
    if (!text_len || text_len > 1048576) return NULL;
    wchar_t *s = text_len < 512 ? small : malloc((text_len + 1) * sizeof(*s));
    if (!s) return NULL;
    *length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)text, (int)text_len, s, (int)text_len);
    if (!*length) { if (s != small) free(s); return NULL; }
    s[*length] = L'\0';
    return s;
}

// Grow in steps and keep the largest size, so a run of lines never
// reallocates. Logical units are quarter pixels in both directions.
static bool fine_strip(int w, int h) {
    if (strip.pixels && strip.w >= w && strip.h >= h) return true;
    if (!allocate(&strip, greater(strip.w, (w + 511) & ~511), greater(strip.h, h))) return false;
    XFORM grid = {1, 0, 0, 1.f / FINE, 0, 0};
    SetGraphicsMode(strip.dc, GM_ADVANCED);
    return SetWorldTransform(strip.dc, &grid) != 0;
}

int64_t bm_measure(SLICE(text), int64_t size, int64_t weight) {
    wchar_t small[512];
    int length = 0;
    wchar_t *s = convert(text, text_len, small, &length);
    if (!s) return 0;
    SIZE b = {0};
    if (fine_strip(512, px(56))) {
        HGDIOBJ prev = SelectObject(strip.dc, face((int)size, (int)weight));
        GetTextExtentPoint32W(strip.dc, s, length, &b);
        SelectObject(strip.dc, prev);
    }
    if (s != small) free(s);
    return ((int64_t)b.cx * 96 + bm_dpi * FINE - 1) / (bm_dpi * FINE);
}

void bm_text(SLICE(text), int64_t x, int64_t y, int64_t w, int64_t size, int64_t weight, uint32_t color, int64_t align) {
    int l = px(x), width = px(x + w) - l;
    int height = px(size * 2 + 4), t = px(y) - height / 2;
    if (!canvas.pixels || width < 1 || l >= clip.right || l + width <= clip.left ||
        t + height <= clip.top || t >= clip.bottom) return;
    width = lesser(width, canvas.w);
    if (!fine_strip(512, greater(px(56), height))) return;
    wchar_t small[512];
    int length = 0;
    wchar_t *s = convert(text, text_len, small, &length);
    if (!s) return;
    HGDIOBJ previous = SelectObject(strip.dc, face((int)size, (int)weight));
    SIZE bounds = {0};
    GetTextExtentPoint32W(strip.dc, s, length, &bounds);
    int inked = (bounds.cx + FINE - 1) / FINE;
    int used = lesser(width, inked + 4);
    SelectObject(strip.dc, previous);
    if (!fine_strip(used * FINE, height)) { if (s != small) free(s); return; }
    previous = SelectObject(strip.dc, face((int)size, (int)weight));
    if (inked < width) {
        if (align == 1) l += (width - inked) / 2;
        else if (align == 2) l += width - inked;
    }
    for (int row = 0; row < height; row++)
        memset(strip.pixels + row * strip.w, 0, (size_t)used * FINE * 4);
    RECT layout = {0, 0, used * FINE, height * FINE};
    // Shorten a long line here. The system's own ellipsis layout is several
    // times slower, and most mail rows end in one.
    bool plain = !wcspbrk(s, L"\t\r\n");
    if (plain && inked > width) {
        SIZE dots = {0}, part;
        int fit = 0;
        GetTextExtentPoint32W(strip.dc, L"\x2026", 1, &dots);
        if (GetTextExtentExPointW(strip.dc, s, length, greater(0, width * FINE - dots.cx), &fit, NULL, &part) &&
            fit > 0 && fit < length) {
            if (IS_HIGH_SURROGATE(s[fit-1])) --fit;
            while (fit > 0 && s[fit-1] == L' ') --fit;
            s[fit] = 0x2026;
            length = fit + 1;
            inked = width;
        }
    }
    if (plain && inked <= width)
        ExtTextOutW(strip.dc, 0, (layout.bottom - bounds.cy) / 2, 0, NULL, s, (UINT)length, NULL);
    else DrawTextW(strip.dc, s, length, &layout, DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS | DT_VCENTER);
    SelectObject(strip.dc, previous);
    GdiFlush();
    if (s != small) free(s);
    int left = greater(l, clip.left), right = lesser(l + used, clip.right);
    // Segoe UI has no medium cut. Widen each stem slightly for that weight.
    int spread = face_index((int)weight) == SYSTEM_FACE + BM_MEDIUM ? greater(1, (px(size) + 8) / 18) : 0;
    for (int j = greater(t, clip.top); j < lesser(t+height, clip.bottom); ++j) {
        const uint32_t *mask = strip.pixels + (j-t) * strip.w;
        uint32_t *dst = canvas.pixels + j * canvas.w;
        for (int i = left; i < right; i++) {
            const uint32_t *fine = mask + (i-l) * FINE;
            unsigned a = 0;
            if (!spread && !(fine[0] | fine[1] | fine[2] | fine[3])) continue;
            for (int k = 0; k < FINE; ++k) {
                unsigned ink = fine[k] & 255;
                for (int n = 1; n <= spread && ink < 255; ++n)
                    if (i > l || k >= n) ink = greater((int)ink, (int)(fine[k-n] & 255));
                a += ink;
            }
            a = (a + FINE / 2) / FINE;
            if (a) dst[i] = over(dst[i], color, a);
        }
    }
}

int32_t bm_glass(int64_t x, int64_t y, int64_t w, int64_t h, int64_t r) {
    (void)x; (void)y; (void)w; (void)h; (void)r;
    return 0;
}
void bm_seal(void) {}
