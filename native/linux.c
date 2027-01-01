#include "linux.h"
#include "launch.h"
#include <X11/Xatom.h>
#include <X11/cursorfont.h>
#include <X11/extensions/shape.h>
#include <X11/keysym.h>
#include <X11/Xutil.h>
#include <errno.h>
#include <fcntl.h>
#include <locale.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

Desktop desktop;
#define D desktop.display
#define W desktop.window
#define S desktop.scale
static bool initial, maximized;
static int resize_edge = -1;
static Atom atom(const char *s) { return XInternAtom(D, s, False); }

#include "linux_drop.h"

static void notify(void) {
    char byte = 1;
    ssize_t n = write(desktop.pipe_fd[1], &byte, 1);
    (void)n;
}

static void wm_message(Atom type, long a, long b, long c, long d, long e) {
    XEvent msg = {0};
    msg.xclient.type = ClientMessage;
    msg.xclient.display = D;
    msg.xclient.window = W;
    msg.xclient.message_type = type;
    msg.xclient.format = 32;
    long *p = msg.xclient.data.l;
    p[0] = a; p[1] = b; p[2] = c; p[3] = d; p[4] = e;
    XSendEvent(D, DefaultRootWindow(D), False, SubstructureRedirectMask | SubstructureNotifyMask, &msg);
    XFlush(D);
}

static void round_window(void) {
    int r = maximized ? 0 : 13*S, w = desktop.width, h = desktop.height;
    if (r > 48 || w < r*2 || h < r*2) return;
    XRectangle rects[98];
    int n = 0;
    for (int i = 0; i < r; ++i) {
        double dy = r - i - .5;
        int inset = (int)(r + .5 - bm_corner_sqrt(r*r - dy*dy));
        rects[n++] = (XRectangle){inset, i, w - inset*2, 1};
        rects[n++] = (XRectangle){inset, h - 1 - i, w - inset*2, 1};
    }
    rects[n++] = (XRectangle){0, r, w, h - r*2};
    XShapeCombineRectangles(D, W, ShapeBounding, 0, 0, rects, n, ShapeSet, Unsorted);
}

static void install_icon(void) {
    static const uint8_t bytes[] = {
#embed "../assets/boltmail.argb"
    };
    _Static_assert(sizeof bytes == 48 * 48 * 4, "Expected a 48px ARGB app icon");
    unsigned long data[2 + 48 * 48] = {48, 48};
    for (size_t i = 0; i < 48 * 48; ++i) {
        const uint8_t *p = bytes + i * 4;
        data[i+2] = (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
    }
    XChangeProperty(D, W, atom("_NET_WM_ICON"), XA_CARDINAL, 32, PropModeReplace,
                    (const unsigned char *)data, 2 + 48 * 48);
}

int32_t bm_window(int64_t width, int64_t height) {
#ifdef __GLIBC__
    // Fixed-size mail batches coexist with occasional large JSON buffers.
    // Return those pages when freed instead of raising glibc's adaptive
    // mmap threshold and retaining the largest transfer on the UI heap.
    if (!getenv("MALLOC_ARENA_MAX")) mallopt(M_ARENA_MAX, 2);
    if (!getenv("MALLOC_MMAP_THRESHOLD_")) mallopt(M_MMAP_THRESHOLD, 128 * 1024);
    if (!getenv("MALLOC_TRIM_THRESHOLD_")) mallopt(M_TRIM_THRESHOLD, 128 * 1024);
#endif
    setlocale(LC_CTYPE, "");
    D = XOpenDisplay(NULL);
    if (!D) return 0;
    desktop.screen = DefaultScreen(D);
    desktop.visual = DefaultVisual(D, desktop.screen);
    desktop.depth = DefaultDepth(D, desktop.screen);
    desktop.colors = DefaultColormap(D, desktop.screen);
    int screen_w = DisplayWidth(D, desktop.screen), screen_h = DisplayHeight(D, desktop.screen);
    const char *scale = getenv("BOLTMAIL_SCALE");
    S = scale && !strcmp(scale, "2") ? 2 : 1;
    if (!scale && screen_w >= 2800 && screen_h >= 1600) S = 2;
    width *= S; height *= S;
    if (width > screen_w - 48) width = screen_w - 48;
    if (height > screen_h - 112) height = screen_h - 112;
    if (width < 560*S) width = 560*S;
    if (height < 420*S) height = 420*S;
    char selection[64];
    snprintf(selection, sizeof(selection), "_NET_WM_CM_S%d", desktop.screen);
    XVisualInfo visual;
    if (XGetSelectionOwner(D, atom(selection)) != None && XMatchVisualInfo(D, desktop.screen, 32, TrueColor, &visual)) {
        XRenderPictFormat *f = XRenderFindVisualFormat(D, visual.visual);
        if (f && f->direct.alphaMask && !getenv("BOLTMAIL_OPAQUE")) {
            desktop.visual = visual.visual;
            desktop.depth = 32;
            desktop.colors = XCreateColormap(D, DefaultRootWindow(D), visual.visual, AllocNone);
            desktop.argb = true;
        }
    }
    XSetWindowAttributes setup = {0};
    setup.colormap = desktop.colors;
    setup.event_mask = ExposureMask | StructureNotifyMask | KeyPressMask | KeyReleaseMask | ButtonPressMask |
        ButtonReleaseMask | PointerMotionMask | FocusChangeMask | LeaveWindowMask | PropertyChangeMask;
    W = XCreateWindow(D, DefaultRootWindow(D), (screen_w - width)/2, (screen_h - height - 48)/2,
        width, height, 0, desktop.depth, InputOutput, desktop.visual,
        CWColormap | CWEventMask | CWBorderPixel | CWBackPixel, &setup);
    XStoreName(D, W, "Boltmail");
    install_icon();
    init_file_drops();
    XClassHint class_hint = {"boltmail", "Boltmail"};
    XSetClassHint(D, W, &class_hint);
    XSizeHints hints = { .flags = PMinSize | USPosition, .x = (int)(screen_w - width)/2, .y = (int)(screen_h - height - 48)/2, .min_width = 560*S, .min_height = 420*S };
    XSetWMNormalHints(D, W, &hints);
    Atom motif = atom("_MOTIF_WM_HINTS");
    unsigned long decorations[5] = {2, 0, 0, 0, 0};
    XChangeProperty(D, W, motif, motif, 32, PropModeReplace, (unsigned char *)decorations, 5);
    if (desktop.argb)
        XChangeProperty(D, W, atom("_KDE_NET_WM_BLUR_BEHIND_REGION"), XA_CARDINAL, 32, PropModeReplace, NULL, 0);
    desktop.wm_delete = atom("WM_DELETE_WINDOW");
    XSetWMProtocols(D, W, &desktop.wm_delete, 1);
    desktop.net_state = atom("_NET_WM_STATE");
    desktop.max_x = atom("_NET_WM_STATE_MAXIMIZED_HORZ");
    desktop.max_y = atom("_NET_WM_STATE_MAXIMIZED_VERT");
    desktop.moveresize = atom("_NET_WM_MOVERESIZE");
    desktop.clipboard = atom("CLIPBOARD");
    desktop.utf8 = atom("UTF8_STRING");
    desktop.targets = atom("TARGETS");
    desktop.paste = atom("BOLTMAIL_PASTE");
    XSetLocaleModifiers("");
    desktop.method = XOpenIM(D, NULL, NULL, NULL);
    if (desktop.method)
        desktop.input = XCreateIC(desktop.method, XNInputStyle, XIMPreeditNothing | XIMStatusNothing,
                                  XNClientWindow, W, XNFocusWindow, W, NULL);
    if (pipe2(desktop.pipe_fd, O_CLOEXEC | O_NONBLOCK) < 0) return 0;
    bm_set_waker(notify);
    bm_allocate(width, height);
    round_window();
    XMapRaised(D, W);
    XFlush(D);
    initial = true;
    return 1;
}

int32_t bm_haptic(int32_t command) { (void)command; return 0; }

int32_t bm_reduce_motion(void) {
    const char *home = getenv("HOME"), *config = getenv("XDG_CONFIG_HOME");
    if ((!config || !*config) && !home) return 0;
    for (int version = 4; version >= 3; --version) {
        char path[4096], line[512];
        if (config && *config) snprintf(path, sizeof(path), "%s/gtk-%d.0/settings.ini", config, version);
        else snprintf(path, sizeof(path), "%s/.config/gtk-%d.0/settings.ini", home, version);
        FILE *file = fopen(path, "r");
        if (!file) continue;
        while (fgets(line, sizeof(line), file)) {
            char value[8];
            if (sscanf(line, " gtk-enable-animations = %7s", value) == 1) {
                fclose(file);
                return !strcasecmp(value, "false") || !strcmp(value, "0");
            }
        }
        fclose(file);
    }
    return 0;
}

int32_t bm_dark(void) {
    const char *theme = getenv("GTK_THEME");
    if (theme) return strcasestr(theme, "dark") != NULL;
    const char *home = getenv("HOME");
    if (!home) return 0;
    char path[4096];
    snprintf(path, sizeof(path), "%s/.config/gtk-3.0/settings.ini", home);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    char line[512];
    int dark = 0;
    while (fgets(line, sizeof(line), f)) {
        if (strstr(line, "gtk-application-prefer-dark-theme") && (strstr(line, "true") || strchr(line, '1'))) dark = 1;
        if (strstr(line, "gtk-theme-name") && strcasestr(line, "dark")) dark = 1;
    }
    fclose(f);
    return dark;
}

static bool recording_keys;

void bm_command(int64_t command) {
    switch (command) {
        case BM_RECORD_START: case BM_RECORD_END: recording_keys = command == BM_RECORD_START; break;
        case BM_MINIMIZE: XIconifyWindow(D, W, desktop.screen); break;
        case BM_MAXIMIZE: wm_message(desktop.net_state, 2, desktop.max_x, desktop.max_y, 1, 0); break;
        case BM_DRAG:
            XUngrabPointer(D, CurrentTime);
            wm_message(desktop.moveresize, desktop.root_x, desktop.root_y, resize_edge < 0 ? 8 : resize_edge, 1, 1);
            break;
        case BM_PASTE: XConvertSelection(D, desktop.clipboard, desktop.utf8, desktop.paste, W, CurrentTime); break;
        case BM_FOCUS:
            XMapRaised(D, W);
            wm_message(atom("_NET_ACTIVE_WINDOW"), 1, CurrentTime, 0, 0, 0);
            break;
        case BM_BEEP: XBell(D, 0); break;
    }
    XFlush(D);
}

void bm_cursor(int64_t style) {
    if (style < 0 || style > 5 || desktop.pointer == style) return;
    static const unsigned shapes[] = {XC_left_ptr, XC_hand2, XC_xterm, XC_fleur, XC_sb_v_double_arrow, XC_sb_h_double_arrow};
    if (style && !desktop.cursors[style]) desktop.cursors[style] = XCreateFontCursor(D, shapes[style]);
    desktop.pointer = (int)style;
    XDefineCursor(D, W, desktop.cursors[style]);
    XFlush(D);
}

static bool private_copy;

static void release_selection(void) {
    if (desktop.selection && private_copy) wipe(desktop.selection, strlen(desktop.selection));
    free(desktop.selection);
    desktop.selection = NULL;
    private_copy = false;
}

void bm_copy(SLICE(text)) {
    release_selection();
    desktop.selection = copy_bytes(text, text_len);
    if (!desktop.selection) return;
    XSetSelectionOwner(D, desktop.clipboard, W, CurrentTime);
    XFlush(D);
}

int32_t bm_private_copy(SLICE(text)) {
    bm_copy(text, text_len);
    private_copy = desktop.selection != NULL;
    return private_copy;
}

void bm_expire_copy(void) {
    // Drop only the bytes we own. Never replace another application's
    // selection, even if it just took ownership on the X server.
    if (private_copy) release_selection();
}

static void selection_request(XSelectionRequestEvent *req) {
    XEvent reply = {0};
    reply.xselection = (XSelectionEvent){ .type = SelectionNotify, .display = D,
        .requestor = req->requestor, .selection = req->selection, .target = req->target,
        .time = req->time, .property = None };
    Atom prop = req->property == None ? req->target : req->property;
    if (req->target == desktop.targets) {
        Atom types[] = {desktop.utf8, XA_STRING, desktop.targets};
        XChangeProperty(D, req->requestor, prop, XA_ATOM, 32, PropModeReplace, (unsigned char *)types, 3);
        reply.xselection.property = prop;
    } else if (desktop.selection && (req->target == desktop.utf8 || req->target == XA_STRING)) {
        XChangeProperty(D, req->requestor, prop, req->target, 8, PropModeReplace,
            (unsigned char *)desktop.selection, (int)strlen(desktop.selection));
        reply.xselection.property = prop;
    }
    XSendEvent(D, req->requestor, False, 0, &reply);
}

static int mods(unsigned int state) {
    return ((state & (ControlMask | Mod4Mask)) ? BM_CTRL : 0) |
           ((state & ShiftMask) ? BM_SHIFT : 0) | ((state & Mod1Mask) ? BM_ALT : 0) |
           ((state & Button1Mask) ? BM_BUTTON : 0);
}

static int keycode(KeySym sym) {
    if (sym >= XK_F2 && sym <= XK_F12) return BM_MENU + 1 + (int)(sym - XK_F2);
    switch (sym) {
        case XK_BackSpace: return 8;
        case XK_Tab: case XK_ISO_Left_Tab: return 9;
        case XK_Return: case XK_KP_Enter: return 13;
        case XK_Escape: return 27;
        case XK_Delete: return 127;
        case XK_Up: return BM_UP; case XK_Down: return BM_DOWN;
        case XK_Left: return BM_LEFT; case XK_Right: return BM_RIGHT;
        case XK_Home: return BM_HOME; case XK_End: return BM_END;
        case XK_Page_Up: return BM_PGUP; case XK_Page_Down: return BM_PGDOWN;
        case XK_F1: return BM_F1; case XK_Menu: return BM_MENU;
        default: return sym >= 32 && sym < 127 ? (int)sym : 0;
    }
}

static int edge(int x, int y) {
    if (maximized) return -1;
    int right = desktop.width - 4*S, bottom = desktop.height - 4*S;
    bool left = x < 4*S, top = y < 4*S;
    if (top) return left ? 0 : x >= right ? 2 : 1;
    if (y >= bottom) return left ? 6 : x >= right ? 4 : 5;
    return left ? 7 : x >= right ? 3 : -1;
}

// Keep spawned desktop tools separate from the keyring and chooser processes,
// which own their wait statuses. No timer or background thread is necessary.
static pid_t children[16];
static unsigned child_count;

static void collect_desktop_tools(void) {
    for (unsigned i = 0; i < child_count;) {
        int status;
        pid_t rc = waitpid(children[i], &status, WNOHANG);
        if (rc > 0 || (rc < 0 && errno == ECHILD)) children[i] = children[--child_count];
        else ++i;
    }
}

static int32_t start_tool(char *path, char **args, bool silent) {
    collect_desktop_tools();
    if (child_count == sizeof children / sizeof *children) return 0;
    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init(&actions)) return 0;
    int rc = 0;
    if (silent) {
        rc = posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
        if (!rc) rc = posix_spawn_file_actions_adddup2(&actions, STDOUT_FILENO, STDERR_FILENO);
    }
    pid_t pid;
    if (!rc) rc = bm_launch(&pid, path, args, &actions);
    posix_spawn_file_actions_destroy(&actions);
    if (!rc) children[child_count++] = pid;
    return rc == 0;
}

int32_t bm_alert(int32_t deliver) {
    if (!getenv("DBUS_SESSION_BUS_ADDRESS") || access("/usr/bin/gdbus", X_OK)) return 0;
    if (!deliver) return 1;
    char *args[] = { "gdbus", "call", "--session", "--timeout", "4", "--dest", "org.freedesktop.Notifications",
        "--object-path", "/org/freedesktop/Notifications", "--method", "org.freedesktop.Notifications.Notify",
        "Boltmail", "0", "x-office-calendar", "Calendar reminder", "Open Boltmail for event details.",
        "[]", "{'suppress-sound': <true>}", "10000", NULL };
    return start_tool("/usr/bin/gdbus", args, true);
}

#include "linux_notifications.h"

void bm_next(Input *ev, BUFFER(text), int64_t timeout, uint64_t owner) {
    (void)owner; // X11 delivers ConfigureNotify directly to the outer loop.
    if (child_count) collect_desktop_tools();
    static Time last_click;
    static int last_x, last_y;
    *ev = (Input){0};
    for (;;) {
        ev->width = desktop.width / S; ev->height = desktop.height / S;
        if (initial) { initial = false; ev->kind = BM_RESIZE; return; }
        if (drop_event(ev, text, text_len)) return;
        if (!XPending(D)) {
            struct pollfd fds[] = {{ConnectionNumber(D), POLLIN, 0}, {desktop.pipe_fd[0], POLLIN, 0}, {-1, 0, 0}};
            int wait = (int)timeout;
            if (mail_poll(ev, &fds[2], &wait)) return;
            int rc = poll(fds, 3, wait);
            if (rc < 0 && errno == EINTR) continue;
            if (rc <= 0 || (fds[1].revents & POLLIN) || fds[2].revents) {
                if (rc > 0) { char buf[64]; ssize_t n = read(desktop.pipe_fd[0], buf, sizeof(buf)); (void)n; }
                ev->kind = rc == 0 ? BM_TIMEOUT : BM_WAKE;
                return;
            }
        }
        XEvent x;
        XNextEvent(D, &x);
        if (XFilterEvent(&x, W)) continue;
        switch (x.type) {
            case Expose:
                if (!x.xexpose.count) bm_end();
                break;
            case ConfigureNotify: {
                while (XCheckTypedWindowEvent(D, W, ConfigureNotify, &x)) {}
                if (x.xconfigure.width == desktop.width && x.xconfigure.height == desktop.height) break;
                bm_allocate(x.xconfigure.width, x.xconfigure.height);
                round_window();
                ev->kind = BM_RESIZE;
                ev->width = desktop.width / S; ev->height = desktop.height / S;
                return;
            }
            case PropertyNotify:
                if (x.xproperty.atom == desktop.net_state) {
                    Atom actual; int format; unsigned long count, remaining; unsigned char *values = NULL;
                    maximized = false;
                    if (XGetWindowProperty(D, W, desktop.net_state, 0, 64, False, XA_ATOM, &actual,
                        &format, &count, &remaining, &values) == Success && values) {
                        for (unsigned long i = 0; i < count; ++i)
                            if (((Atom *)values)[i] == desktop.max_x) maximized = true;
                        XFree(values);
                    }
                    round_window();
                }
                break;
            case ClientMessage:
                if ((Atom)x.xclient.data.l[0] == desktop.wm_delete) { ev->kind = BM_QUIT; return; }
                drag_message(&x.xclient);
                break;
            case DestroyNotify: ev->kind = BM_QUIT; return;
            case FocusIn: case FocusOut:
                if (x.xfocus.mode == NotifyGrab || x.xfocus.mode == NotifyUngrab) break;
                if (desktop.input) {
                    if (x.type == FocusIn) XSetICFocus(desktop.input);
                    else XUnsetICFocus(desktop.input);
                }
                ev->kind = BM_ACTIVATION;
                ev->key = x.type == FocusIn;
                return;
            case LeaveNotify: ev->kind = BM_MOVE; ev->x = ev->y = -1; return;
            case MotionNotify: {
                while (XEventsQueued(D, QueuedAlready)) {
                    XEvent next;
                    XPeekEvent(D, &next);
                    if (next.type != MotionNotify) break;
                    XNextEvent(D, &x);
                }
                ev->kind = BM_MOVE;
                ev->x = x.xmotion.x / S; ev->y = x.xmotion.y / S;
                ev->mods = mods(x.xmotion.state);
                return;
            }
            case ButtonRelease:
                if (x.xbutton.button != 1) break;
                ev->kind = BM_RELEASE;
                ev->x = x.xbutton.x / S; ev->y = x.xbutton.y / S;
                return;
            case ButtonPress: {
                XButtonEvent b = x.xbutton;
                desktop.root_x = b.x_root; desktop.root_y = b.y_root;
                ev->x = b.x / S; ev->y = b.y / S;
                ev->mods = mods(b.state);
                if (b.button == 6 || b.button == 7) {
                    ev->kind = BM_HORIZONTAL; ev->key = 4;
                    ev->delta = b.button == 6 ? -56 : 56;
                    return;
                }
                if (b.button == 4 || b.button == 5) {
                    ev->kind = BM_WHEEL; ev->delta = b.button == 4 ? -56 : 56;
                    return;
                }
                if (b.button != 1 && b.button != 3) break;
                resize_edge = edge(b.x, b.y);
                if (resize_edge >= 0 && b.button == 1) { bm_command(BM_DRAG); break; }
                ev->kind = b.button == 3 ? BM_SECONDARY : BM_PRIMARY;
                if (b.button == 1 && b.time - last_click < 320 && abs(b.x - last_x) <= 4 && abs(b.y - last_y) <= 4) {
                    ev->kind = BM_DOUBLE;
                    last_click = 0;
                } else last_click = b.button == 1 ? b.time : 0;
                last_x = b.x; last_y = b.y;
                return;
            }
            case KeyRelease:
            case KeyPress: {
                KeySym base = XLookupKeysym(&x.xkey, 0);
                if (recording_keys && IsModifierKey(base)) {
                    int bit = (base == XK_Control_L || base == XK_Control_R || base == XK_Super_L || base == XK_Super_R) ? BM_CTRL :
                              (base == XK_Shift_L || base == XK_Shift_R) ? BM_SHIFT :
                              (base == XK_Alt_L || base == XK_Alt_R) ? BM_ALT : 0;
                    if (!bit) break;
                    int flags = mods(x.xkey.state);
                    *ev = (Input){.kind=BM_MODIFIERS, .mods=x.type == KeyPress ? flags | bit : flags & ~bit};
                    return;
                }
                if (x.type == KeyRelease) break;
                KeySym sym;
                Status status = 0;
                int n = desktop.input ?
                    Xutf8LookupString(desktop.input, &x.xkey, (char *)text, (int)text_len, &sym, &status) :
                    XLookupString(&x.xkey, (char *)text, (int)text_len, &sym, NULL);
                if (status == XBufferOverflow || n < 0) n = 0;
                ev->key = keycode(base);
                ev->mods = mods(x.xkey.state);
                if (!ev->key && !n) break;
                ev->kind = BM_KEY;
                if (n > 0 && text[0] >= 32 && text[0] != 127 && !(ev->mods & BM_CTRL)) ev->length = n;
                return;
            }
            case SelectionRequest: selection_request(&x.xselectionrequest); break;
            case SelectionClear: release_selection(); break;
            case SelectionNotify:
                if (x.xselection.selection == xdnd[SELECTION]) { handle_file_selection(&x.xselection); break; }
                if (x.xselection.property == desktop.paste) {
                    Atom actual; int format; unsigned long count, more; unsigned char *value = NULL;
                    if (XGetWindowProperty(D, W, desktop.paste, 0, (long)(text_len/4), True, AnyPropertyType,
                        &actual, &format, &count, &more, &value) == Success && value) {
                        if (format == 8 && !more) ev->length = (int64_t)copy_out(text, text_len, value, count);
                        XFree(value);
                        ev->kind = BM_TEXT;
                        return;
                    }
                }
                break;
        }
    }
}

int32_t bm_open(SLICE(url)) {
    if (url_len < 9 || memcmp(url, "https://", 8) || url_len > 16384) return 0;
    char *s = copy_bytes(url, url_len);
    if (!s) return 0;
    char *args[] = { "xdg-open", s, NULL };
    int32_t ok = start_tool("xdg-open", args, false);
    free(s);
    return ok;
}

size_t bm_choose(int32_t save, SLICE(name), BUFFER(output)) {
    int fds[2];
    if (pipe2(fds, O_CLOEXEC)) return 0;
    char filename[512] = "--filename=";
    if (name_len < 400 && name_len && !memchr(name, '/', name_len))
        memcpy(filename + strlen(filename), name, name_len);
    char *args[] = {"zenity", "--file-selection", save ? "--save" : NULL, save ? filename : NULL, NULL};
    posix_spawn_file_actions_t actions;
    pid_t pid;
    int rc = posix_spawn_file_actions_init(&actions);
    if (!rc) {
        rc = posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO);
        if (!rc) rc = bm_launch(&pid, "zenity", args, &actions);
        posix_spawn_file_actions_destroy(&actions);
    }
    close(fds[1]);
    ssize_t n = rc ? 0 : read(fds[0], output, output_len);
    close(fds[0]);
    if (rc) return 0;
    int status;
    if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status)) return 0;
    if (n <= 0 || (size_t)n == output_len) return 0;
    if (output[n - 1] == '\n') --n;
    return (size_t)n;
}

void bm_close(void) {
    bm_mail_enable(0);
    bm_drop_zone(0, 0, 0, 0, 0);
    XSetErrorHandler(previous_error);
    bm_set_waker(NULL);
    bm_cancel();
    if (desktop.input) XDestroyIC(desktop.input);
    if (desktop.method) XCloseIM(desktop.method);
    bm_dispose_fonts();
    XRenderFreePicture(D, desktop.canvas);
    XFreePixmap(D, desktop.pixels);
    XFreeGC(D, desktop.gc);
    XDestroyWindow(D, W);
    XCloseDisplay(D);
    bm_dispose_outlines();
    release_selection();
}
