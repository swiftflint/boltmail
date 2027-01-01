#pragma once
#include "window.h"

// The main thread owns a single highlighted target. Its generation changes
// when the editor is parked, closed or obscured. Never attach a late drop
// to the draft that happens to replace it.
enum { DROP_LIMIT = 8, DROP_BYTES = 65536 };
typedef struct {
    uint8_t *paths;
    size_t length;
    int count;
} LocalFiles;
static struct {
    int64_t x, y, w, h, editor;
    bool hover, changed, ready;
    LocalFiles files;
} drop_zone;

void bm_drop_zone(int64_t x, int64_t y, int64_t w, int64_t h, int64_t editor) {
    if (drop_zone.editor != editor) {
        free(drop_zone.files.paths);
        memset(&drop_zone, 0, sizeof drop_zone);
        drop_zone.editor = editor;
    }
    drop_zone.x = x; drop_zone.y = y; drop_zone.w = w; drop_zone.h = h;
}

static bool drop_inside(int64_t x, int64_t y) {
    return drop_zone.editor && !drop_zone.ready && x >= drop_zone.x && y >= drop_zone.y &&
           x < drop_zone.x + drop_zone.w && y < drop_zone.y + drop_zone.h;
}

static bool drop_highlight(bool inside) {
    if (drop_zone.hover == inside || drop_zone.ready) return false;
    drop_zone.hover = inside;
    drop_zone.changed = true;
    return true;
}

// One event, one batch. Separate paths with NUL so spaces, quotes, Unicode
// and even line breaks in a filename can't introduce another attachment.
static bool drop_append(LocalFiles *list, const uint8_t *path, size_t n) {
    if (list->count >= DROP_LIMIT) { list->count = DROP_LIMIT + 1; return false; }
    if (!n || n > 32767 || list->length + 1 + n > DROP_BYTES || memchr(path, 0, n)) return false;
    if (!list->paths && !(list->paths = malloc(DROP_BYTES))) return false;
    if (list->count) list->paths[list->length++] = 0;
    memcpy(list->paths + list->length, path, n);
    list->length += n;
    ++list->count;
    return true;
}

static void drop_submit(LocalFiles files, bool valid) {
    if (drop_zone.ready || !drop_zone.editor) { free(files.paths); return; }
    if (!valid || files.count > DROP_LIMIT) {
        free(files.paths);
        files = (LocalFiles){.count = files.count > DROP_LIMIT ? DROP_LIMIT + 1 : 0};
    }
    drop_zone.files = files;
    drop_zone.ready = true;
    drop_zone.hover = drop_zone.changed = false;
}

static bool drop_event(Input *event, BUFFER(text)) {
    if (drop_zone.ready) {
        LocalFiles files = drop_zone.files;
        *event = (Input){.kind=BM_DROP_FILES, .key=drop_zone.editor, .delta=files.count};
        if (files.length && files.length <= text_len) {
            memcpy(text, files.paths, files.length);
            event->length = (int64_t)files.length;
        }
        free(files.paths);
        drop_zone.files = (LocalFiles){0};
        drop_zone.ready = false;
        return true;
    }
    if (!drop_zone.changed) return false;
    *event = (Input){.kind=BM_DROP_HOVER, .key=drop_zone.editor, .delta=drop_zone.hover};
    drop_zone.changed = false;
    return true;
}
