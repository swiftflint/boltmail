#pragma once
#include "bridge.h"
#include "network.h"

typedef struct {
    int64_t kind, x, y, key, mods, delta, width, height, length;
} Input;
enum { BM_RESIZE = 1, BM_PRIMARY, BM_SECONDARY, BM_MOVE, BM_WHEEL, BM_KEY,
       BM_TEXT, BM_QUIT, BM_WAKE, BM_RELEASE, BM_DOUBLE, BM_APPEARANCE, BM_ACTIVATION, BM_TIMEOUT,
       BM_DROP_HOVER, BM_DROP_FILES, BM_MAIL_OPEN, BM_MAIL_FAILED, BM_MAIL_AUTH, BM_MODIFIERS, BM_HORIZONTAL };
enum { BM_CTRL = 1, BM_SHIFT = 2, BM_ALT = 4, BM_BUTTON = 8 };
enum { BM_LEFT = 256, BM_RIGHT, BM_UP, BM_DOWN, BM_HOME, BM_END,
       BM_PGUP, BM_PGDOWN, BM_F1, BM_MENU };
enum { BM_MINIMIZE = 1, BM_MAXIMIZE, BM_DRAG, BM_PASTE, BM_FOCUS, BM_BEEP, BM_RECORD_START, BM_RECORD_END };

bool bm_sounds_enabled(void);
void bm_sound(int32_t id);
int32_t bm_window(int64_t width, int64_t height);
void bm_next(Input *event, BUFFER(text), int64_t timeout, uint64_t owner);
int64_t bm_millis(void);
void bm_command(int64_t command);
void bm_menu_binding(int64_t key, int64_t mods, int64_t next, int64_t flags);
// Zero asks for permission, one delivers a redacted local reminder.
int32_t bm_alert(int32_t deliver);
// Native clicks return only the opaque token. Clearing withdraws this
// account's notifications and invalidates outstanding callbacks.
int32_t bm_mail_enable(int32_t enable);
int32_t bm_mail_alert(int64_t token, SLICE(sender), SLICE(subject), SLICE(preview), int32_t priority);
int32_t bm_dark(void);
int32_t bm_reduce_motion(void);
int32_t bm_haptic(int32_t command);
void bm_cursor(int64_t style);
void bm_drop_zone(int64_t x, int64_t y, int64_t w, int64_t h, int64_t editor);
void bm_close(void);
// Nonzero when the window is composited over a native material.
int32_t bm_begin(int64_t dark, uint32_t color, int64_t opaque, int32_t intermediate);
void bm_end(void);
void bm_rect(int64_t x, int64_t y, int64_t w, int64_t h, int64_t r, uint32_t color, int64_t alpha);
// Opaque vertical ramp with a highlight stop one third of the way down.
// Opaque stops at 0, 1/6, 1/2 and 1. Keep the specular edge above the label.
void bm_gradient(int64_t x, int64_t y, int64_t w, int64_t h, int64_t r, uint32_t top, uint32_t shoulder, uint32_t middle, uint32_t bottom);
void bm_clip(int64_t x, int64_t y, int64_t w, int64_t h);
int64_t bm_measure(SLICE(text), int64_t size, int64_t weight);
void bm_text(SLICE(text), int64_t x, int64_t y, int64_t w, int64_t size, int64_t weight, uint32_t color, int64_t align);
int32_t bm_portrait_put(int32_t key, SLICE(pixels));
int32_t bm_portrait(int32_t key, int64_t x, int64_t y, int64_t size);
void bm_icon(SLICE(name), int64_t x, int64_t y, int64_t size, uint32_t color, double cosine, double sine);
int32_t bm_glass(int64_t x, int64_t y, int64_t w, int64_t h, int64_t r);
void bm_focus_layer(int64_t x, int64_t y);
void bm_seal(void);
void bm_copy(SLICE(text));
int32_t bm_private_copy(SLICE(text));
void bm_expire_copy(void);
int32_t bm_open(SLICE(url));
size_t bm_choose(int32_t save, SLICE(name), BUFFER(output));
