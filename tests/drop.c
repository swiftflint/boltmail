// An independent XDND source for the native integration tests. No test hooks
// in the app. Hold stdin open to verify hover or change tabs before delivery.
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static Display *d;
static Window from, to;
static Atom atom(const char *name) { return XInternAtom(d, name, False); }

static void send_drag(const char *type, long a, long b, long c, long e) {
    XEvent msg = {0};
    msg.xclient = (XClientMessageEvent){.type=ClientMessage, .display=d, .window=to,
        .format=32, .message_type=atom(type), .data.l={(long)from, a, b, c, e}};
    assert(XSendEvent(d, to, False, NoEventMask, &msg));
    XFlush(d);
}

int main(int argc, char **argv) {
    assert(argc >= 5);
    alarm(10);
    d = XOpenDisplay(NULL);
    assert(d);
    to = (Window)strtoul(argv[1], NULL, 0);
    from = XCreateSimpleWindow(d, DefaultRootWindow(d), 0, 0, 1, 1, 0, 0, 0);
    Atom sel = atom("XdndSelection"), uris = atom("text/uri-list"), copy = atom("XdndActionCopy");
    Atom status = atom("XdndStatus"), done = atom("XdndFinished");
    int x, y;
    Window child;
    assert(XTranslateCoordinates(d, to, DefaultRootWindow(d), atoi(argv[2]), atoi(argv[3]), &x, &y, &child));
    XSetSelectionOwner(d, sel, from, CurrentTime);
    if (!strcmp(argv[4], "many")) {
        Atom types[] = {XA_STRING, atom("UTF8_STRING"), atom("text/plain"), uris};
        XChangeProperty(d, from, atom("XdndTypeList"), XA_ATOM, 32, PropModeReplace, (unsigned char *)types, 4);
        send_drag("XdndEnter", (5L << 24) | 1, 0, 0, 0);
    } else send_drag("XdndEnter", 5L << 24, !strcmp(argv[4], "text") ? XA_STRING : uris, 0, 0);
    send_drag("XdndPosition", 0, ((uint32_t)x << 16) | (uint16_t)y, CurrentTime, copy);
    for (;;) {
        XEvent msg;
        XNextEvent(d, &msg);
        if (msg.type == ClientMessage && msg.xclient.message_type == status) {
            if (!(msg.xclient.data.l[1] & 1)) {
                send_drag("XdndLeave", 0, 0, 0, 0);
                puts("outside");
                break;
            }
            assert((Atom)msg.xclient.data.l[4] == copy);
            puts("inside");
            fflush(stdout);
            if (getchar() == 'x') {
                send_drag("XdndLeave", 0, 0, 0, 0);
                break;
            }
            send_drag("XdndDrop", 0, CurrentTime, 0, 0);
        } else if (msg.type == SelectionRequest) {
            XSelectionRequestEvent req = msg.xselectionrequest;
            assert(req.selection == sel && req.target == uris && req.requestor == to);
            if (!strcmp(argv[4], "hold")) {
                puts("waiting");
                fflush(stdout);
                (void)getchar();
            }
            XChangeProperty(d, to, req.property, uris, 8, PropModeReplace, (unsigned char *)"", 0);
            for (int i = 5; i < argc; ++i) {
                XChangeProperty(d, to, req.property, uris, 8, PropModeAppend, (unsigned char *)argv[i], (int)strlen(argv[i]));
                XChangeProperty(d, to, req.property, uris, 8, PropModeAppend, (unsigned char *)"\r\n", 2);
            }
            XEvent response = {0};
            response.xselection = (XSelectionEvent){.type=SelectionNotify, .display=d, .requestor=to,
                .selection=sel, .target=uris, .property=req.property, .time=req.time};
            assert(XSendEvent(d, to, False, NoEventMask, &response));
            XFlush(d);
        } else if (msg.type == ClientMessage && msg.xclient.message_type == done) {
            puts(msg.xclient.data.l[1] ? "copied" : "rejected");
            break;
        }
    }
    XCloseDisplay(d);
    return 0;
}
