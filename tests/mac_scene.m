// Exercise the retained commands without a window, using Foundation geometry.
#include "mac_scene.h"
#include <assert.h>

static void title(Scene *s, NSRect r, const char *text) {
    Command label = {.op = Print, .rect = r, .length = (uint32_t)strlen(text)};
    assert(scene_record(s, label, (Bytes)text));
}

static NSRect damage_bounds(Scene *s) {
    NSRect areas[DamageRegions], bounds = NSZeroRect;
    unsigned count = scene_damage(s, areas);
    for (unsigned i = 0; i < count; ++i) bounds = NSUnionRect(bounds, areas[i]);
    return bounds;
}

static void test_welcome_damage(Scene *s, NSRect window) {
    NSRect areas[DamageRegions];
    NSRect center = NSMakeRect(460, 254, 220, 200);
    Command a = {.op = Emblem, .rect = NSMakeRect(0, 0, 360, 360), .offset = 1};
    Command b = {.op = Emblem, .rect = NSMakeRect(780, 348, 360, 360), .offset = 4};
    Command badge = {.op = Emblem, .rect = NSMakeRect(66, 308, 14, 14), .offset = 5};
    for (int i = 0; i < 2; ++i) {
        scene_reset(s, window, false, i != 0);
        a.color = b.color = (uint32_t)i;
        assert(scene_record(s, a, NULL) && scene_record(s, b, NULL));
        assert(scene_record(s, badge, NULL));
        title(s, center, "Welcome");
    }
    assert(scene_damage(s, areas) == 2 && s->split);
    assert(NSContainsRect(areas[0], a.rect) && NSContainsRect(areas[1], b.rect));
    for (int i = 0; i < 2; ++i) assert(!NSIntersectsRect(center, areas[i]));
    scene_reset(s, window, false, true);
    assert(scene_record(s, a, NULL) && scene_record(s, b, NULL));
    NSRect old = badge.rect;
    badge.rect = NSOffsetRect(old, 0, 110);
    assert(scene_record(s, badge, NULL));
    title(s, center, "Welcome");
    assert(scene_damage(s, areas) == 2 && s->split);
    assert(NSContainsRect(areas[0], old) && NSContainsRect(areas[1], badge.rect));
    scene_reset(s, NSInsetRect(window, 0, -50), false, true);
    assert(!s->partial && !s->split);
}

int main(void) {
    Scene s = {0};
    NSRect window = NSMakeRect(0, 0, 1140, 708);
    NSRect row = NSMakeRect(270, 117, 410, 22);
    NSRect toolbar = NSMakeRect(896, 8, 136, 34);
    Command icon = {.op = Image, .rect = NSMakeRect(905, 17, 16, 16),
                    .bitmap = bitmaps, .cosine = 1};
    scene_reset(&s, window, false, false);
    assert(!s.partial);
    title(&s, row, "Inbox");
    assert(scene_record(&s, icon, NULL));

    // Unchanged frames and a turning icon should never invalidate the inbox.
    for (int i = 0; i < 2; ++i) {
        scene_reset(&s, window, false, true);
        assert(s.partial);
        title(&s, row, "Inbox");
        if (i) { icon.cosine = 0; icon.sine = 1; }
        assert(scene_record(&s, icon, NULL));
        NSRect dirty = damage_bounds(&s);
        assert(!NSIntersectsRect(row, dirty));
        assert(i ? NSContainsRect(dirty, icon.rect) : NSIsEmptyRect(dirty));
    }
    // Same byte count, different text. The icon remains unchanged.
    scene_reset(&s, window, false, true);
    title(&s, row, "Lists");
    assert(scene_record(&s, icon, NULL));
    assert(NSContainsRect(damage_bounds(&s), row));
    assert(!NSIntersectsRect(damage_bounds(&s), toolbar));
    assert(s.used == 5 && !memcmp(s.text, "Lists", 5));

    // Include the old extent of removed or displaced controls.
    scene_reset(&s, window, false, true);
    title(&s, row, "Lists");
    assert(NSContainsRect(damage_bounds(&s), icon.rect));
    scene_reset(&s, window, false, true);
    NSRect next = NSOffsetRect(row, 0, 48);
    title(&s, next, "Mail");
    NSRect dirty = damage_bounds(&s);
    assert(NSContainsRect(dirty, row) && NSContainsRect(dirty, next));

    // Only the button changes when an accent ramp is repainted. Colors
    // must not advance the retained text cursor or invalidate its row.
    Command button = {.op = Gradient, .rect = toolbar, .color = 0x5079ff, .shoulder = 0x2063ff,
                      .middle = 0x085efc, .bottom = 0x0857eb, .radius = 10};
    for (int i = 0; i < 5; ++i) {
        scene_reset(&s, window, false, i != 0);
        if (i == 2) button.middle++;
        if (i == 3) button.bottom++;
        if (i == 4) button.shoulder++;
        assert(scene_record(&s, button, NULL));
        title(&s, row, "Inbox");
        if (i > 0) {
            NSRect damage = damage_bounds(&s);
            assert(!NSIntersectsRect(row, damage));
            assert(i == 1 ? NSIsEmptyRect(damage) : NSContainsRect(damage, toolbar));
            assert(s.used == 5 && !memcmp(s.text, "Inbox", 5));
        }
    }

    // A native glass surface has its own origin. Resize/move forces a full paint.
    scene_reset(&s, toolbar, true, true);
    assert(!s.partial && scene_record(&s, icon, NULL));
    scene_reset(&s, toolbar, true, true);
    icon.color = 0xffffff;
    assert(scene_record(&s, icon, NULL));
    dirty = damage_bounds(&s);
    assert(NSContainsRect(dirty, NSMakeRect(9, 9, 16, 16)) && NSMaxX(dirty) < 34);
    scene_reset(&s, NSOffsetRect(toolbar, 2, 0), true, true);
    assert(!s.partial);
    test_welcome_damage(&s, window);
    free(s.ops);
    free(s.text);
    return 0;
}
