#pragma once
#include "file_drop.h"
#include <X11/Xproto.h>
#include <strings.h>

// XDND uses a separate selection. Only negotiate copying a local URI list,
// never text, the clipboard, or the file manager's move/delete action.
enum DragAtom { AWARE, ENTER, TYPES, POSITION, STATUS, LEAVE, DROP, FINISHED, COPY, SELECTION, URIS, RESULT, DRAG_ATOMS };
static Atom xdnd[DRAG_ATOMS];
static struct {
    Window source;
    int64_t editor;
    bool supported, waiting;
    Time time;
} drag;
static XErrorHandler previous_error;

static int drag_error(Display *display, XErrorEvent *error) {
    // The source may have quit before a status reply reaches its window.
    if (error->error_code == BadWindow && error->resourceid != W &&
        (error->request_code == X_SendEvent || error->request_code == X_GetProperty)) return 0;
    return previous_error(display, error);
}

static void init_file_drops(void) {
    char *types[DRAG_ATOMS] = {"XdndAware", "XdndEnter", "XdndTypeList", "XdndPosition", "XdndStatus",
        "XdndLeave", "XdndDrop", "XdndFinished", "XdndActionCopy", "XdndSelection", "text/uri-list", "BOLTMAIL_DROP"};
    XInternAtoms(D, types, DRAG_ATOMS, False, xdnd);
    unsigned long version = 5;
    XChangeProperty(D, W, xdnd[AWARE], XA_ATOM, 32, PropModeReplace, (unsigned char *)&version, 1);
    previous_error = XSetErrorHandler(drag_error);
}

static void drag_reply(Atom type, long flags, Atom action) {
    if (!drag.source) return;
    XEvent msg = {0};
    msg.xclient = (XClientMessageEvent){.type=ClientMessage, .display=D, .window=drag.source,
        .message_type=type, .format=32};
    msg.xclient.data.l[0] = (long)W;
    msg.xclient.data.l[1] = flags;
    msg.xclient.data.l[type == xdnd[STATUS] ? 4 : 2] = (long)action;
    XSendEvent(D, drag.source, False, NoEventMask, &msg);
    XFlush(D);
}

static bool offers_files(const long *data) {
    if (!(data[1] & 1)) {
        for (int i = 2; i < 5; ++i) if ((Atom)data[i] == xdnd[URIS]) return true;
        return false;
    }
    Atom actual;
    int format;
    unsigned long count, more;
    unsigned char *types = NULL;
    bool found = false;
    if (XGetWindowProperty(D, drag.source, xdnd[TYPES], 0, 256, False, XA_ATOM, &actual, &format,
        &count, &more, &types) == Success && actual == XA_ATOM && format == 32 && types) {
        for (unsigned long i = 0; i < count; ++i) if (((Atom *)types)[i] == xdnd[URIS]) found = true;
    }
    if (types) XFree(types);
    return found;
}

static void drag_end(void) {
    drop_highlight(false);
    memset(&drag, 0, sizeof drag);
}

static void drag_message(XClientMessageEvent *message) {
    long *data = message->data.l;
    Atom type = message->message_type;
    if (message->format != 32 || message->window != W || !data[0]) return;
    if (type == xdnd[ENTER]) {
        drag_end();
        drag.source = (Window)data[0];
        drag.editor = drop_zone.editor;
        unsigned version = (uint32_t)data[1] >> 24;
        drag.supported = drag.editor && version >= 3 && version <= 5 && offers_files(data);
    } else if (drag.source == (Window)data[0]) {
        if (type == xdnd[LEAVE]) { drag_end(); return; }
        if (drag.waiting) return;
        if (type == xdnd[POSITION]) {
            int x, y;
            Window child;
            bool accept = drag.supported && drag.editor == drop_zone.editor &&
                XTranslateCoordinates(D, DefaultRootWindow(D), W, (int16_t)((uint32_t)data[2] >> 16),
                    (int16_t)data[2], &x, &y, &child) && x >= 0 && y >= 0 && drop_inside(x / S, y / S);
            drop_highlight(accept);
            // Bit 1 requests further motion updates when the pointer leaves the editor.
            drag_reply(xdnd[STATUS], 2 | accept, accept ? xdnd[COPY] : None);
        } else if (type == xdnd[DROP]) {
            if (!drag.supported || !drop_zone.hover || drag.editor != drop_zone.editor) {
                drag_reply(xdnd[FINISHED], 0, None);
                drag_end();
                return;
            }
            drop_highlight(false);
            drag.time = (Time)data[2];
            drag.waiting = true;
            XDeleteProperty(D, W, xdnd[RESULT]);
            XConvertSelection(D, xdnd[SELECTION], xdnd[URIS], xdnd[RESULT], W, drag.time);
            XFlush(D);
        }
    }
}

static int uri_hex(unsigned char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static bool read_file_uri(LocalFiles *files, unsigned char *line, size_t n) {
    if (n < 7 || strncasecmp((char *)line, "file:", 5)) return false;
    size_t i = 5;
    if (line[i] == '/' && line[i+1] == '/') {
        i += 2;
        if (n - i >= 10 && !strncasecmp((char *)line + i, "localhost/", 10)) i += 9;
    }
    if (i >= n || line[i] != '/') return false;
    size_t len = 0;
    while (i < n) {
        unsigned char c = line[i++];
        if (!c || c == '#' || c == '?' || c == '\r') return false;
        if (c == '%') {
            if (n - i < 2) return false;
            int a = uri_hex(line[i++]), b = uri_hex(line[i++]);
            if (a < 0 || b < 0) return false;
            c = (unsigned char)(a * 16 + b);
            if (c == 0 || c == '/') return false;
        }
        line[len++] = c;
    }
    return len > 1 && line[1] != '/' && drop_append(files, line, len);
}

static bool read_uri_list(LocalFiles *files, unsigned char *data, size_t n) {
    size_t start = 0;
    while (start < n) {
        size_t end = start;
        while (end < n && data[end] != '\n') ++end;
        size_t len = end - start;
        if (len && data[end-1] == '\r') --len;
        if (len && data[start] != '#' && !read_file_uri(files, data + start, len)) return false;
        start = end + 1;
    }
    return files->count > 0;
}

static void handle_file_selection(XSelectionEvent *event) {
    if (!drag.waiting || event->requestor != W || event->target != xdnd[URIS] ||
        (drag.time != CurrentTime && event->time != drag.time)) return;
    bool current = drag.editor && drag.editor == drop_zone.editor;
    LocalFiles files = {0};
    bool valid = false;
    Atom actual;
    int format;
    unsigned long count, more;
    unsigned char *data = NULL;
    if (current && event->property == xdnd[RESULT] &&
        XGetWindowProperty(D, W, xdnd[RESULT], 0, DROP_BYTES/4, True, xdnd[URIS], &actual, &format,
            &count, &more, &data) == Success && actual == xdnd[URIS] && format == 8 && !more && data) {
        valid = read_uri_list(&files, data, count);
    }
    if (data) XFree(data);
    XDeleteProperty(D, W, xdnd[RESULT]);
    drag_reply(xdnd[FINISHED], valid, valid ? xdnd[COPY] : None);
    if (current) drop_submit(files, valid);
    drag_end();
}
