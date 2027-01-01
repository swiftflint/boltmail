// AppKit owns the backing stores, native materials and display scale. Keeping
// a small display list lets AppKit repaint an exposed region without another
// pass through the mailbox or a second window-sized bitmap in the process.
#import "mac.h"
#include "pixels.h"
#include "emblem.h"
#include "mac_scene.h"
#include "fonts.h"
#import <CoreText/CoreText.h>
#include <math.h>

@interface BMCanvas : NSView {
@public
    Scene scene;
}
@end

// Resolve dynamically so a Mac with an older runtime can use the same binary.
@protocol BMGlassHost
@property(nonatomic, strong) NSView *contentView;
@property(nonatomic) CGFloat cornerRadius;
@end

static NSWindow *window;
enum { Toolbar, Popover, LayerCount };
static BMCanvas *base, *surface[LayerCount];
static NSView<BMGlassHost> *glass[LayerCount], *controlGlass;
static NSRect controlWell;
static bool systemWell;
static Scene *target;
static bool glassUsed[LayerCount], glassAllowed, darkPalette, intermediateFrame;
static NSRect caret;
static CGFontRef resources[BM_FONT_COUNT];
static NSFont *fonts[49][BM_FONT_SLOTS];
static NSString *families[BM_ROLES];
static NSFont *variants[BM_ROLES][BM_VARIANTS];
static bool fontChanged;
static NSParagraphStyle *paragraph[3];
static CGImageRef welcome[BM_ART_SURFACES];
static BMArtFrame artFrames[BM_ART_SURFACES];
static unsigned welcomeUsed;
static CGImageRef pictures[sizeof(bitmaps) / sizeof(*bitmaps)][2];

void bm_installed_families(BMFamilySink add) {
    @autoreleasepool {
        NSArray *names = CFBridgingRelease(CTFontManagerCopyAvailableFontFamilyNames());
        for (NSString *name in names) add(name.UTF8String);
    }
}

// Ask Core Text for the nearest face in this family. Requiring the family
// prevents a removed font silently turning into an unrelated system face.
static NSFont *familyFace(NSString *name, int variant) {
    static const CGFloat weights[] = {0, 0.23, 0.30};
    NSString *family = (__bridge NSString *)kCTFontFamilyNameAttribute;
    NSDictionary *attrs = @{family: name,
        (__bridge NSString *)kCTFontTraitsAttribute:
            @{(__bridge NSString *)kCTFontWeightTrait: @(weights[variant]),
              (__bridge NSString *)kCTFontSlantTrait: @0}};
    CTFontDescriptorRef request = CTFontDescriptorCreateWithAttributes((__bridge CFDictionaryRef)attrs);
    if (!request) return nil;
    NSSet *required = [NSSet setWithObject:family];
    CTFontDescriptorRef match = CTFontDescriptorCreateMatchingFontDescriptor(request, (__bridge CFSetRef)required);
    CFRelease(request);
    if (!match) return nil;
    CTFontRef result = CTFontCreateWithFontDescriptor(match, 14, NULL);
    CFRelease(match);
    return (__bridge_transfer NSFont *)result;
}

bool bm_set_family(int role, const char *name) {
    @autoreleasepool {
        for (int i = 0; i < BM_VARIANTS; ++i) {
            variants[role][i] = nil;
            for (int j = 0; j <= 48; ++j) fonts[j][bm_first_face(role) + i] = nil;
        }
        fontChanged = true;
        families[role] = name ? [NSString stringWithUTF8String:name] : nil;
        if (!name) return true;
        if (families[role]) variants[role][0] = familyFace(families[role], 0);
        return variants[role][0] != nil;
    }
}

static NSFont *font(int size, int weight) {
    if (size < 1 || size > 48) size = 14;
    int style = bm_face_slot(weight, bm_font_roles);
    NSFont *face = fonts[size][style];
    if (!face && style >= BM_FONT_COUNT) {
        int role = (style - BM_FONT_COUNT) / BM_VARIANTS;
        int variant = style - bm_first_face(role);
        if (!variants[role][variant]) {
            variants[role][variant] = familyFace(families[role], variant) ?: variants[role][0];
        }
        NSFont *baseFace = variants[role][variant];
        CTFontRef scaled = CTFontCreateCopyWithAttributes((__bridge CTFontRef)baseFace, size, NULL, NULL);
        face = (__bridge_transfer NSFont *)scaled;
        fonts[size][style] = face ?: baseFace;
        return fonts[size][style];
    }
    if (!face) {
        if (!resources[style]) {
            BMFont data = bm_fonts[style];
            CGDataProviderRef bytes = CGDataProviderCreateWithData(NULL, data.bytes, data.length, NULL);
            if (bytes) {
                resources[style] = CGFontCreateWithDataProvider(bytes);
                CGDataProviderRelease(bytes);
            }
        }
        if (resources[style]) {
            CTFontRef ct = CTFontCreateWithGraphicsFont(resources[style], size, NULL, NULL);
            if (ct) face = (__bridge_transfer NSFont *)ct;
        }
        if (!face) face = [NSFont systemFontOfSize:size weight:NSFontWeightRegular];
        fonts[size][style] = face;
    }
    return face;
}

static NSColor *ink(uint32_t rgb, int a) {
    return [NSColor colorWithSRGBRed:((rgb >> 16) & 255) / 255.0 green:((rgb >> 8) & 255) / 255.0
                                blue:(rgb & 255) / 255.0 alpha:a / 255.0];
}

static NSString *string(Bytes s, size_t n) {
    return [[NSString alloc] initWithBytes:s length:n encoding:NSUTF8StringEncoding] ?: @"";
}

static NSColor *foreground(const Command *c, bool adaptive) {
    if (adaptive) {
        switch (c->color) {
            case 0xffffff: if (darkPalette) return NSColor.labelColor; break;
            case 0x000000: if (!darkPalette) return NSColor.labelColor; break;
            case 0xbababa: case 0x8d8d8d: case 0x888888: case 0x6d6d6d:
                return NSColor.secondaryLabelColor;
            case 0xf43f5e: case 0xd22d49: return NSColor.systemRedColor;
            case 0x3b82f6: case 0x437dfb: return NSColor.systemBlueColor;
        }
    }
    return ink(c->color, c->alpha);
}

static void free_pixels(void *owner, const void *bytes, size_t count) {
    (void)owner; (void)count;
    free((void *)bytes);
}

static CGImageRef picture(const Bitmap *b, bool high) {
    CGImageRef *slot = &pictures[b - bitmaps][high];
    if (*slot) return *slot;
    int size = b->size * (1 + high);
    size_t count = (size_t)size * size * b->channels;
    uint8_t *pixels = malloc(count);
    if (!pixels || !bm_unpack(b, high, pixels, count)) { free(pixels); return NULL; }
    CGDataProviderRef data = CGDataProviderCreateWithData(NULL, pixels, count, free_pixels);
    if (!data) { free(pixels); return NULL; }
    if (b->channels == 1) {
        CGFloat decode[] = {1, 0};
        *slot = CGImageMaskCreate(size, size, 8, 8, size, data, decode, true);
    } else {
        CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        *slot = CGImageCreate(size, size, 8, 32, size * 4, space,
                              kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedFirst,
                              data, NULL, true, kCGRenderingIntentDefault);
        CGColorSpaceRelease(space);
    }
    CGDataProviderRelease(data);
    return *slot;
}

#include "photo.h"
typedef CGImageRef PhotoSurface;
static CGImageRef native_image(CGDataProviderRef data, size_t width, size_t height) {
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGImageRef image = CGImageCreate(width, height, 8, 32, width * 4, space,
                          kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedFirst,
                          data, NULL, true, kCGRenderingIntentDefault);
    CGColorSpaceRelease(space);
    CGDataProviderRelease(data);
    return image;
}
static PhotoSurface photo_create(Bytes bytes) {
    uint8_t *copy = malloc(BM_FACE_BYTES);
    if (!copy) return NULL;
    memcpy(copy, bytes, BM_FACE_BYTES);
    CGDataProviderRef data = CGDataProviderCreateWithData(NULL, copy, BM_FACE_BYTES, free_pixels);
    if (!data) { free(copy); return NULL; }
    return native_image(data, BM_FACE, BM_FACE);
}
static void photo_release(PhotoSurface image) { CGImageRelease(image); }
static void photo_paint(PhotoSurface image, int32_t key, int64_t x, int64_t y, int64_t size) {
    (void)image;
    // Keep an index in the retained command. A later account change or LRU
    // eviction cannot leave a scene with a dangling CGImageRef.
    scene_record(target, (Command){.op = Image, .rect = NSMakeRect(x, y, size, size),
                     .offset = (uint32_t)key, .alpha = 255}, NULL);
}
#include "photo_cache.h"
static void release_message_pixels(void *owner, const void *bytes, size_t count) {
    (void)owner;
    wipe((char *)bytes, count);
    free((void *)bytes);
}
static PhotoSurface picture_create(uint8_t *pixels, unsigned w, unsigned h) {
    CGDataProviderRef data = CGDataProviderCreateWithData(NULL, pixels, w * h * 4u, release_message_pixels);
    if (!data) { bm_free_image(pixels, w, h); return NULL; }
    return native_image(data, w, h);
}
static void picture_release(PhotoSurface image, unsigned w, unsigned h) {
    (void)w; (void)h;
    photo_release(image);
}
static void picture_paint(PhotoSurface image, int32_t slot, unsigned sw, unsigned sh,
                          int64_t x, int64_t y, int64_t w, int64_t h) {
    (void)image; (void)sw; (void)sh;
    scene_record(target, (Command){.op = MailImage, .rect = NSMakeRect(x, y, w, h),
                     .offset = (uint32_t)slot, .alpha = 255}, NULL);
}
#include "picture_cache.h"

static void draw_image(CGContextRef context, NSRect r, const Command *c, CGFloat scale, bool adaptive) {
    const Bitmap *b = c->bitmap;
    CGImageRef image = c->op == MailImage && c->offset < BM_IMAGE_SLOTS ? reading_images[c->offset].surface :
                       c->op == Emblem && c->offset < BM_ART_SURFACES ? welcome[c->offset] :
                       b ? picture(b, r.size.width * scale > b->size) : cached_photo((int32_t)c->offset);
    if (!image) return;
    CGContextSaveGState(context);
    if (b && (c->cosine != 1 || c->sine != 0)) {
        CGContextTranslateCTM(context, NSMidX(r), NSMidY(r));
        CGContextConcatCTM(context, CGAffineTransformMake(c->cosine, c->sine, -c->sine, c->cosine, 0, 0));
        CGContextTranslateCTM(context, -NSMidX(r), -NSMidY(r));
    }
    CGContextTranslateCTM(context, r.origin.x, NSMaxY(r));
    CGContextScaleCTM(context, 1, -1);
    CGContextSetInterpolationQuality(context, kCGInterpolationHigh);
    CGRect local = CGRectMake(0, 0, r.size.width, r.size.height);
    if (c->op == Emblem && c->offset < BM_ART_SURFACES) {
        const BMArtFrame frame = artFrames[c->offset];
        CGFloat side = bm_art_size(c->offset);
        CGFloat k = r.size.width / side;
        CGContextDrawImage(context, CGRectMake(frame.x*k, (side-frame.y-frame.h)*k, frame.w*k, frame.h*k), image);
    } else if (b && b->channels == 1) {
        CGContextClipToMask(context, local, image);
        [foreground(c, adaptive) setFill];
        CGContextFillRect(context, local);
    } else {
        CGContextDrawImage(context, local, image);
    }
    CGContextRestoreGState(context);
}

static void draw_text(Scene *s, NSRect r, const Command *c) {
    NSFont *face = font(c->size, c->weight);
    if (!paragraph[c->align]) {
        NSMutableParagraphStyle *style = [[NSMutableParagraphStyle alloc] init];
        style.alignment = c->align == 1 ? NSTextAlignmentCenter : c->align == 2 ? NSTextAlignmentRight : NSTextAlignmentLeft;
        style.lineBreakMode = NSLineBreakByTruncatingTail;
        paragraph[c->align] = [style copy];
    }
    NSDictionary *attrs = @{NSFontAttributeName: face, NSForegroundColorAttributeName: foreground(c, s->glass),
                            NSParagraphStyleAttributeName: paragraph[c->align]};
    CGFloat h = ceil(face.ascender - face.descender + face.leading);
    r.origin.y = floor(NSMidY(r) - h / 2.0);
    r.size.height = h + 2;
    NSString *value = string(s->text + c->offset, c->length);
    [value drawInRect:r withAttributes:attrs];
}

@implementation BMCanvas
- (BOOL)isFlipped { return YES; }
- (BOOL)isOpaque { return NO; }
- (NSView *)hitTest:(NSPoint)p { (void)p; return nil; }
- (void)drawRect:(NSRect)dirty {
    CGContextRef ctx = NSGraphicsContext.currentContext.CGContext;
    CGFloat scale = self.window.backingScaleFactor;
    // A view-backed layer is cleared by AppKit on invalidation. Do not clear
    // a shared graphics context, which could erase the native glass behind us.
    CGContextSaveGState(ctx);
    NSRect prev = NSZeroRect;
    for (size_t i = 0; i < scene.count; i++) {
        const Command *c = &scene.ops[i];
        NSRect r = NSOffsetRect(c->rect, -scene.origin.x, -scene.origin.y);
        if (!NSIntersectsRect(r, dirty) || !NSIntersectsRect(c->rect, c->clip)) continue;
        if (scene.split && ![self needsToDrawRect:r]) continue;
        if (!NSEqualRects(prev, c->clip)) {
            CGContextRestoreGState(ctx);
            CGContextSaveGState(ctx);
            prev = c->clip;
            CGContextClipToRect(ctx, NSOffsetRect(c->clip, -scene.origin.x, -scene.origin.y));
        }
        switch (c->op) {
            case Print: draw_text(&scene, r, c); break;
            case Emblem:
            case MailImage:
            case Image: draw_image(ctx, r, c, scale, scene.glass); break;
            case Gradient: {
                CGFloat stops[] = {0, 1.0 / 6, 0.5, 1};
                CGFloat values[16];
                uint32_t rgb[] = {c->color, c->shoulder, c->middle, c->bottom};
                for (int k = 0; k < 4; k++) {
                    values[4*k] = ((rgb[k] >> 16) & 255) / 255.0;
                    values[4*k+1] = ((rgb[k] >> 8) & 255) / 255.0;
                    values[4*k+2] = (rgb[k] & 255) / 255.0;
                    values[4*k+3] = 1;
                }
                CGContextSaveGState(ctx);
                CGPathRef path = CGPathCreateWithRoundedRect(r, c->radius, c->radius, NULL);
                CGContextAddPath(ctx, path);
                CGPathRelease(path);
                CGContextClip(ctx);
                CGGradientRef ramp = CGGradientCreateWithColorComponents(NSColorSpace.sRGBColorSpace.CGColorSpace, values, stops, 4);
                CGContextDrawLinearGradient(ctx, ramp, r.origin, CGPointMake(r.origin.x, NSMaxY(r)), 0);
                CGGradientRelease(ramp);
                CGContextRestoreGState(ctx);
                break;
            }
            case Box: {
                [ink(c->color, c->alpha) setFill];
                if (!c->radius) CGContextFillRect(ctx, r);
                else {
                    CGPathRef path = CGPathCreateWithRoundedRect(r, c->radius, c->radius, NULL);
                    CGContextAddPath(ctx, path);
                    CGContextFillPath(ctx);
                    CGPathRelease(path);
                }
                break;
            }
        }
    }
    CGContextRestoreGState(ctx);
}
- (void)dealloc {
    if (scene.text) wipe((char *)scene.text, scene.bytes);
    free(scene.text);
    free(scene.ops);
}
@end

static void reset(BMCanvas *view, NSRect r, bool onGlass) {
    target = &view->scene;
    scene_reset(target, r, onGlass, intermediateFrame);
}

static void invalidate(BMCanvas *view) {
    Scene *s = &view->scene;
    if (!s->partial) { [view setNeedsDisplay:YES]; return; }
    NSRect areas[DamageRegions];
    unsigned count = scene_damage(s, areas);
    for (unsigned i = 0; i < count; ++i) [view setNeedsDisplayInRect:areas[i]];
}

void bm_install_canvas(NSWindow *w, NSVisualEffectView *background) {
    window = w;
    base = [[BMCanvas alloc] initWithFrame:background.bounds];
    base.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    base.wantsLayer = YES;
    base.layerContentsRedrawPolicy = NSViewLayerContentsRedrawDuringViewResize;
    [background addSubview:base];
    if (@available(macOS 26.0, *)) {
        Class cls = NSClassFromString(@"NSGlassEffectView");
        if (cls && [cls instancesRespondToSelector:@selector(setContentView:)] &&
            [cls instancesRespondToSelector:@selector(setCornerRadius:)]) {
            for (int i = 0; i < LayerCount; ++i) {
                glass[i] = [[cls alloc] initWithFrame:NSZeroRect];
                surface[i] = [[BMCanvas alloc] initWithFrame:NSZeroRect];
                surface[i].wantsLayer = YES;
                surface[i].layerContentsRedrawPolicy = NSViewLayerContentsRedrawDuringViewResize;
                surface[i].autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
                glass[i].contentView = surface[i];
                glass[i].hidden = YES;
                [background addSubview:glass[i]];
            }
        }
    }
}

// The standard controls remain in the titlebar above the canvas. Use their
// actual frames for the backing capsule, including changes in system spacing.
NSRect bm_measure_controls(void) {
    controlWell = NSZeroRect;
    if (!window || !base || (window.styleMask & NSWindowStyleMaskFullScreen)) return controlWell;
    NSButton *buttons[] = { [window standardWindowButton:NSWindowCloseButton],
        [window standardWindowButton:NSWindowMiniaturizeButton], [window standardWindowButton:NSWindowZoomButton] };
    NSRect group = NSZeroRect;
    for (unsigned i = 0; i < 3; ++i) {
        NSButton *button = buttons[i];
        if (!button || button.window != window || button.isHiddenOrHasHiddenAncestor) return controlWell;
        NSRect b = [button convertRect:button.bounds toView:base];
        if (NSIsEmptyRect(b)) return controlWell;
        group = i ? NSUnionRect(group, b) : b;
    }
    if (NSMidY(group) < 10 || NSMidY(group) > 40 || NSWidth(group) > 92) return controlWell;
    CGFloat width = ceil(NSWidth(group) + 16);
    CGFloat height = MAX(30, ceil(NSHeight(group) + 14));
    controlWell = NSMakeRect(MAX(2, round(NSMidX(group) - width / 2)),
                             MAX(1, round(NSMidY(group) - height / 2)), width, height);
    // A native toolbar can already provide the group material. Do not layer
    // another glass effect over an existing system effect.
    Class glassClass = NSClassFromString(@"NSGlassEffectView");
    systemWell = false;
    for (NSView *v = buttons[0].superview; v && glassClass; v = v.superview) {
        if ([v isKindOfClass:glassClass]) { systemWell = true; break; }
    }
    return controlWell;
}

static void draw_control_well(bool solid) {
    bool visible = !NSIsEmptyRect(controlWell) && !systemWell;
    bool useGlass = visible && glassAllowed;
    if (useGlass && !controlGlass) {
        Class cls = NSClassFromString(@"NSGlassEffectView");
        controlGlass = [[cls alloc] initWithFrame:controlWell];
        [window.contentView addSubview:controlGlass positioned:NSWindowBelow relativeTo:glass[Toolbar]];
    }
    if (controlGlass) {
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        if ([controlGlass isHidden] == useGlass) controlGlass.hidden = !useGlass;
        if (useGlass && !NSEqualRects(controlGlass.frame, controlWell)) controlGlass.frame = controlWell;
        if (useGlass && controlGlass.cornerRadius != NSHeight(controlWell) / 2)
            controlGlass.cornerRadius = NSHeight(controlWell) / 2;
        [CATransaction commit];
    }
    if (!visible || (useGlass && controlGlass)) return;
    int64_t x = NSMinX(controlWell), y = NSMinY(controlWell);
    int64_t w = NSWidth(controlWell), h = NSHeight(controlWell);
    if (!solid) bm_rect(x, y + 2, w, h, h/2, 0x000000, darkPalette ? 26 : 12);
    bm_rect(x, y, w, h, h/2, darkPalette ? 0xffffff : 0x000000, darkPalette ? 40 : 23);
    bm_rect(x + 1, y + 1, w - 2, h - 2, h/2 - 1, darkPalette ? 0x242428 : 0xffffff, solid ? 255 : 217);
}

void bm_release_canvas(void) {
    [controlGlass removeFromSuperview];
    controlGlass = nil;
    controlWell = NSZeroRect;
    bm_portrait_put(-1, NULL, 0);
    for (int i = 0; i < BM_ART_SURFACES; ++i) {
        if (welcome[i]) CGImageRelease(welcome[i]);
        welcome[i] = NULL;
    }
    target = NULL;
    for (int role = 0; role < BM_ROLES; ++role) bm_set_family(role, NULL);
    for (int i = 0; i < BM_FONT_COUNT; ++i) {
        for (int s = 0; s <= 48; ++s) fonts[s][i] = nil;
        if (resources[i]) CGFontRelease(resources[i]);
        resources[i] = NULL;
    }
    for (size_t i = 0; i < sizeof(bitmaps)/sizeof(*bitmaps); i++) {
        for (int d = 0; d < 2; d++) {
            if (pictures[i][d]) CGImageRelease(pictures[i][d]);
            pictures[i][d] = NULL;
        }
    }
    for (int i = 0; i < LayerCount; ++i) {
        [glass[i] removeFromSuperview];
        glass[i] = nil;
        surface[i] = nil;
    }
    [base removeFromSuperview];
    base = nil;
    window = nil;
}

int32_t bm_begin(int64_t dark, uint32_t color, int64_t opaque, int32_t intermediate) {
    @autoreleasepool {
        NSWorkspace *workspace = NSWorkspace.sharedWorkspace;
        bool solid = opaque || workspace.accessibilityDisplayShouldReduceTransparency ||
                workspace.accessibilityDisplayShouldIncreaseContrast;
        NSAppearanceName name = dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua;
        if (![window.appearance.name isEqual:name]) window.appearance = [NSAppearance appearanceNamed:name];
        memset(glassUsed, 0, sizeof(glassUsed));
        welcomeUsed = 0;
        if (fontChanged) { intermediate = 0; fontChanged = false; }
        intermediateFrame = intermediate && darkPalette == (dark != 0) &&
                            glassAllowed == (!solid && glass[Toolbar] != nil);
        darkPalette = dark != 0;
        glassAllowed = !solid && glass[Toolbar] != nil;
        reset(base, base.bounds, false);
        bm_rect(0, 0, ceil(base.bounds.size.width), ceil(base.bounds.size.height), 0, color,
                solid ? 255 : (dark ? 53 : 39));
        draw_control_well(solid);
        return !solid;
    }
}

void bm_end(void) {
    @autoreleasepool {
        for (int i = 0; i < BM_ART_SURFACES; ++i) {
            if (welcome[i] && !(welcomeUsed & (1u << i))) {
                CGImageRelease(welcome[i]);
                welcome[i] = NULL;
            }
        }
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        for (int i = 0; i < LayerCount; ++i) {
            if (!glass[i]) continue;
            const BOOL hidden = !glassUsed[i];
            if ([glass[i] isHidden] != hidden) glass[i].hidden = hidden;
            if (!hidden) invalidate(surface[i]);
        }
        invalidate(base);
        [window displayIfNeeded];
        [CATransaction commit];
        target = NULL;
    }
}

void bm_clip(int64_t x, int64_t y, int64_t w, int64_t h) {
    if (!target) return;
    target->clip = w < 0 ? target->bounds : NSIntersectionRect(target->bounds, NSMakeRect(x, y, w, h));
}

void bm_rect(int64_t x, int64_t y, int64_t w, int64_t h, int64_t radius, uint32_t color, int64_t alpha) {
    NSRect r = NSMakeRect(x, y, w, h);
    if (w <= 0 || h <= 0) return;
    if (!scene_record(target, (Command){.op = Box, .rect = r, .color = color, .alpha = (uint8_t)alpha,
                          .radius = (uint8_t)MIN(MIN(w/2, h/2), radius)}, NULL)) return;
    if (w == 1 && h >= 12 && h <= 24) caret = r;
}

void bm_gradient(int64_t x, int64_t y, int64_t w, int64_t h, int64_t radius, uint32_t top, uint32_t shoulder, uint32_t middle, uint32_t bottom) {
    if (w <= 0 || h <= 0) return;
    scene_record(target, (Command){.op = Gradient, .rect = NSMakeRect(x, y, w, h),
                 .color = top, .shoulder = shoulder, .middle = middle, .bottom = bottom,
                 .radius = (uint8_t)MIN(MIN(w/2, h/2), radius)}, NULL);
}

int64_t bm_measure(SLICE(text), int64_t size, int64_t weight) {
    if (!text_len) return 0;
    @autoreleasepool {
        NSString *s = string(text, text_len);
        return (int64_t)ceil([s sizeWithAttributes:@{NSFontAttributeName: font((int)size, (int)weight)}].width);
    }
}

void bm_text(SLICE(text), int64_t x, int64_t y, int64_t w, int64_t size, int64_t weight, uint32_t color, int64_t align) {
    if (!target || !text_len) return;
    if (text_len > 16384) {
        text_len = 16384;
        while (text_len && (text[text_len] & 192) == 128) text_len--;
    }
    scene_record(target, (Command){.op = Print, .rect = NSMakeRect(x, y - size, w, size * 2),
                     .color = color, .alpha = 255, .size = (uint8_t)size, .weight = (uint16_t)weight,
                     .align = align == 1 || align == 2 ? (uint8_t)align : 0,
                     .length = (uint32_t)text_len}, text);
}

static bool use_art(int index) {
    if (!welcome[index]) {
        BMArtFrame *frame = &artFrames[index];
        uint8_t *pixels = bm_art_texture(index, frame);
        if (!pixels) return false;
        CGDataProviderRef data = CGDataProviderCreateWithData(NULL, pixels, frame->w * frame->h * 4u, free_pixels);
        if (!data) { free(pixels); return false; }
        welcome[index] = native_image(data, frame->w, frame->h);
        if (!welcome[index]) return false;
    }
    welcomeUsed |= 1u << index;
    return true;
}

void bm_icon(SLICE(name), int64_t x, int64_t y, int64_t size, uint32_t color, double cosine, double sine) {
    int index = bm_welcome_art(name, name_len);
    if (index >= 0) {
        if (!use_art(index)) return;
        scene_record(target, (Command){.op = Emblem, .rect = NSMakeRect(x, y, size, size),
                                       .offset = (uint32_t)index, .alpha = 255}, NULL);
        return;
    }
    const Bitmap *b = bm_bitmap(name, name_len);
    if (!b) return;
    scene_record(target, (Command){.op = Image, .rect = NSMakeRect(x, y, size, size),
                     .color = color, .alpha = 255, .bitmap = b,
                     .cosine = (float)cosine, .sine = (float)sine}, NULL);
}

int32_t bm_glass(int64_t x, int64_t y, int64_t w, int64_t h, int64_t radius) {
    const int layer = y < 48 && h <= 38 ? Toolbar : Popover;
    if (!glassAllowed || glassUsed[layer] || target != &base->scene || w <= 0 || h <= 0) return 0;
    @autoreleasepool {
        NSRect frame = NSMakeRect(x, y, w, h);
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        if (!NSEqualRects(glass[layer].frame, frame)) glass[layer].frame = frame;
        if (glass[layer].cornerRadius != radius) glass[layer].cornerRadius = radius;
        NSRect bounds = NSMakeRect(0, 0, w, h);
        if (!NSEqualRects(surface[layer].frame, bounds)) surface[layer].frame = bounds;
        [CATransaction commit];
        glassUsed[layer] = true;
        reset(surface[layer], frame, true);
        return 1;
    }
}

// The last draw pass outlines the focused control. Put the ring on the
// frontmost canvas that contains its center, including native glass.
void bm_focus_layer(int64_t x, int64_t y) {
    for (int i = LayerCount - 1; i >= 0; --i) {
        if (glassUsed[i] && NSPointInRect(NSMakePoint(x, y), surface[i]->scene.bounds)) {
            target = &surface[i]->scene;
            return;
        }
    }
}

void bm_seal(void) { target = &base->scene; }
NSRect bm_insertion_rect(void) { return caret; }
