#include "win_host.h"
#include "live_resize.h"
#include <windowsx.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <limits.h>

HWND bm_hwnd;
int bm_dpi = 96;
bool bm_contrast, bm_mica;
static HCURSOR cursor;
static int last_appearance = -1;
static bool tracking;
static BMLiveResize live_resize;
enum { BM_NOTIFY = WM_APP + 41, BM_TRAY = WM_APP + 42, CAPACITY = 64 };
typedef struct { Input event; uint8_t bytes[8]; } Message;
static Message ring[CAPACITY];
static unsigned head, count;
static wchar_t surrogate;
static int wheel_remainder;

static bool recording_keys;

static int mods(void) {
    return ((GetKeyState(VK_CONTROL) < 0) ? BM_CTRL : 0) |
           ((GetKeyState(VK_SHIFT) < 0) ? BM_SHIFT : 0) |
           ((GetKeyState(VK_MENU) < 0) ? BM_ALT : 0) |
           ((GetKeyState(VK_LBUTTON) < 0) ? BM_BUTTON : 0);
}

static void push(Message m) {
    if (count && (m.event.kind == BM_MOVE || m.event.kind == BM_RESIZE || m.event.kind == BM_WHEEL)) {
        Message *last = &ring[(head + count - 1) % CAPACITY];
        if (last->event.kind == m.event.kind) {
            if (m.event.kind == BM_WHEEL) m.event.delta += last->event.delta;
            *last = m;
            return;
        }
    }
    if (count >= CAPACITY) return;
    ring[(head + count++) % CAPACITY] = m;
}

static void simple(int kind) { push((Message){.event={.kind=kind}}); }
static void notify(void) { PostMessageW(bm_hwnd, BM_NOTIFY, 0, 0); }

#include "windows_drop.h"

static void resize(HWND h) {
    RECT r;
    if (GetClientRect(h, &r) && r.right > 0 && r.bottom > 0 && !IsIconic(h)) {
        Input size = {.kind=BM_RESIZE, .width=logical(r.right), .height=logical(r.bottom)};
        if (!bm_live_size(&live_resize, size)) push((Message){.event=size});
    }
}

static void accessibility(void) {
    HIGHCONTRASTW contrast = {.cbSize=sizeof(contrast)};
    bm_contrast = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
                  (contrast.dwFlags & HCF_HIGHCONTRASTON);
}

int32_t bm_haptic(int32_t command) { (void)command; return 0; }

int32_t bm_reduce_motion(void) {
    BOOL enabled = TRUE;
    return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0) && !enabled;
}

int32_t bm_dark(void) {
    if (bm_contrast) {
        COLORREF rgb = GetSysColor(COLOR_WINDOW);
        return (GetRValue(rgb) + GetGValue(rgb) + GetBValue(rgb)) < 384;
    }
    DWORD light = 1, bytes = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &light, &bytes);
    return !light;
}

void bm_backdrop(bool dark, bool solid) {
    int style = (dark ? 1 : 0) | (solid ? 2 : 0);
    if (style == last_appearance) return;
    last_appearance = style;
    DWORD alpha = 1, n = sizeof(alpha);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"EnableTransparency", RRF_RT_REG_DWORD, NULL, &alpha, &n);
    BOOL use_dark = dark, composed = FALSE;
    DwmSetWindowAttribute(bm_hwnd, 20, &use_dark, sizeof(use_dark));
    DwmIsCompositionEnabled(&composed);
    // Numeric attributes allow the same executable to run against older SDKs.
    // 38 = DWMWA_SYSTEMBACKDROP_TYPE. 2 selects the long-lived window material.
    OSVERSIONINFOEXW os = {.dwOSVersionInfoSize=sizeof(os), .dwBuildNumber=22621};
    DWORDLONG mask = VerSetConditionMask(0, VER_BUILDNUMBER, VER_GREATER_EQUAL);
    // Some compositors acknowledge unsupported attributes but paint black.
    // Require a build with the Windows 11 system backdrop API.
    bool supported = VerifyVersionInfoW(&os, VER_BUILDNUMBER, mask) && !GetSystemMetrics(SM_REMOTESESSION);
    int backdrop = supported && !solid && alpha && composed ? 2 : 1;
    HRESULT result = DwmSetWindowAttribute(bm_hwnd, 38, &backdrop, sizeof(backdrop));
    bm_mica = SUCCEEDED(result) && backdrop == 2;
    // Cover the client area from the bottom. A top or full margin also makes
    // Windows paint its own caption buttons behind the app’s buttons.
    MARGINS frame = {0, 0, 0, bm_mica ? 32767 : 0};
    if (FAILED(DwmExtendFrameIntoClientArea(bm_hwnd, &frame))) bm_mica = false;
}

static int nonclient(HWND h, LPARAM l) {
    if (IsZoomed(h)) return HTCLIENT;
    RECT r;
    GetWindowRect(h, &r);
    int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l), edge = px(5);
    bool top = y < r.top + edge, bottom = y >= r.bottom - edge;
    bool left = x < r.left + edge, right = x >= r.right - edge;
    if (top) return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
    if (bottom) return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
    return left ? HTLEFT : right ? HTRIGHT : HTCLIENT;
}

static void pointer(int kind, LPARAM l, int delta) {
    POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    if (kind == BM_WHEEL || kind == BM_HORIZONTAL) ScreenToClient(bm_hwnd, &p);
    push((Message){.event={.kind=kind, .x=logical(p.x), .y=logical(p.y), .mods=mods(), .delta=delta}});
}

static int special_key(WPARAM key, int flags) {
    if (key >= VK_F2 && key <= VK_F12 && !(key == VK_F10 && (flags & BM_SHIFT)))
        return BM_MENU + 1 + (int)(key - VK_F2);
    switch (key) {
        case VK_RETURN: return 13;
        case VK_TAB: return 9;
        case VK_ESCAPE: return 27;
        case VK_DELETE: return 127;
        case VK_BACK: return 8;
        case VK_LEFT: return BM_LEFT;
        case VK_RIGHT: return BM_RIGHT;
        case VK_UP: return BM_UP;
        case VK_DOWN: return BM_DOWN;
        case VK_HOME: return BM_HOME;
        case VK_END: return BM_END;
        case VK_PRIOR: return BM_PGUP;
        case VK_NEXT: return BM_PGDOWN;
        case VK_F1: return BM_F1;
        case VK_APPS: return BM_MENU;
        case VK_F10: return (flags & BM_SHIFT) ? BM_MENU : 0;
    }
    if ((flags & (BM_CTRL | BM_ALT)) == BM_CTRL) {
        if (key >= 'A' && key <= 'Z') return (int)(key - 'A') + 'a';
        if (key >= '0' && key <= '9') return (int)key;
        // Map punctuation on the current keyboard layout (including Ctrl+/).
        UINT ch = MapVirtualKeyW((UINT)key, MAPVK_VK_TO_CHAR);
        if (ch >= 32 && ch < 127) return (int)ch;
    }
    return 0;
}

static void typed(wchar_t c) {
    if (c >= 0xd800 && c <= 0xdbff) { surrogate = c; return; }
    wchar_t utf16[2] = {surrogate, c};
    bool pair = surrogate && c >= 0xdc00 && c <= 0xdfff;
    surrogate = 0;
    if (c < 32 || c == 127) return;
    int flags = mods();
    if ((flags & (BM_CTRL | BM_ALT)) == BM_CTRL) return; // already handled by WM_KEYDOWN
    if ((flags & (BM_CTRL | BM_ALT)) == (BM_CTRL | BM_ALT)) flags &= ~(BM_CTRL | BM_ALT);
    int key = c >= 'A' && c <= 'Z' ? (int)c + 32 : c == '?' ? '/' : c < 128 ? (int)c : 0;
    if (c == '?') flags |= BM_SHIFT;
    Message msg = {.event={.kind=BM_KEY, .key=key, .mods=flags}};
    msg.event.length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, utf16 + !pair, 1 + pair,
                                            (char *)msg.bytes, sizeof(msg.bytes), NULL, NULL);
    if (msg.event.length) push(msg);
}

static void remove_icon(UINT id) {
    NOTIFYICONDATAW tray = {.cbSize=sizeof(tray), .hWnd=bm_hwnd, .uID=id};
    Shell_NotifyIconW(NIM_DELETE, &tray);
}

static void remove_alert(void) { remove_icon(1); }

// Keep the shell's callback ID unique. Using one shared icon for overlapping
// balloons can send an older click to the most recently received message.
static UINT mail_icons[8];
static void remove_mail_icon(UINT id) {
    if (id < 2) return;
    remove_icon(id);
    mail_icons[id % 8] = 0;
}

int32_t bm_mail_enable(int32_t enable) {
    if (!enable) for (unsigned i = 0; i < 8; ++i) remove_mail_icon(mail_icons[i]);
    return 1;
}

// Do not cut a UTF-16 surrogate pair when shortening the sender or body.
static void mail_caption(wchar_t *out, size_t capacity, SLICE(text)) {
    if (!text_len || text_len > 1024 || !capacity) return;
    wchar_t *value = wide((const char *)text, (int)text_len);
    if (!value) return;
    size_t n = wcslen(value);
    if (n >= capacity) {
        n = capacity - 2;
        if (n && IS_HIGH_SURROGATE(value[n-1])) --n;
        value[n++] = L'\x2026';
    }
    memcpy(out, value, n * sizeof(*out));
    out[n] = 0;
    free(value);
}

int32_t bm_mail_alert(int64_t token, SLICE(sender), SLICE(subject), SLICE(preview), int32_t priority) {
    if (token < 1 || token >= UINT_MAX) return 0;
    UINT id = (UINT)token + 1;
    NOTIFYICONDATAW tray = {.cbSize=sizeof(tray), .hWnd=bm_hwnd, .uID=id,
        .uFlags=NIF_ICON | NIF_MESSAGE | NIF_TIP, .uCallbackMessage=BM_TRAY};
    tray.hIcon = LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(1));
    if (!tray.hIcon) tray.hIcon = LoadIconW(NULL, IDI_INFORMATION);
    wcscpy(tray.szTip, L"Boltmail");
    remove_mail_icon(mail_icons[id % 8]);
    if (!Shell_NotifyIconW(NIM_ADD, &tray)) return 0;
    mail_icons[id % 8] = id;
    tray.uFlags = NIF_INFO;
    tray.dwInfoFlags = NIIF_INFO | NIIF_RESPECT_QUIET_TIME | NIIF_NOSOUND;
    mail_caption(tray.szInfoTitle, ARRAYSIZE(tray.szInfoTitle), sender, sender_len);
    mail_caption(tray.szInfo, 142, subject, subject_len);
    size_t n = wcslen(tray.szInfo);
    if (preview_len) {
        tray.szInfo[n++] = L'\n';
        mail_caption(tray.szInfo + n, ARRAYSIZE(tray.szInfo) - n, preview, preview_len);
    }
    if (!Shell_NotifyIconW(NIM_MODIFY, &tray)) { remove_mail_icon(id); return 0; }
    FLASHWINFO flash = {sizeof(flash), bm_hwnd, FLASHW_TRAY, priority ? 3u : 1u, 0};
    FlashWindowEx(&flash);
    return 1;
}

int32_t bm_alert(int32_t deliver) {
    if (!deliver) return 1;
    NOTIFYICONDATAW tray = {.cbSize=sizeof(tray), .hWnd=bm_hwnd, .uID=1,
        .uFlags=NIF_ICON | NIF_MESSAGE | NIF_TIP, .uCallbackMessage=BM_TRAY};
    tray.hIcon = LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(1));
    if (!tray.hIcon) tray.hIcon = LoadIconW(NULL, IDI_INFORMATION);
    wcscpy(tray.szTip, L"Boltmail");
    remove_alert();
    if (!Shell_NotifyIconW(NIM_ADD, &tray)) return 0;
    tray.uFlags = NIF_INFO;
    tray.dwInfoFlags = NIIF_INFO | NIIF_NOSOUND;
    wcscpy(tray.szInfoTitle, L"Calendar reminder");
    wcscpy(tray.szInfo, L"Open Boltmail for event details.");
    if (Shell_NotifyIconW(NIM_MODIFY, &tray)) return 1;
    remove_alert();
    return 0;
}

static LRESULT CALLBACK window_proc(HWND h, UINT kind, WPARAM w, LPARAM l) {
    switch (kind) {
        case BM_TRAY:
            if (w != 1) {
                UINT id = (UINT)w;
                if (id < 2 || mail_icons[id % 8] != id) return 0;
                if (l == NIN_BALLOONUSERCLICK || l == WM_LBUTTONUP) {
                    remove_mail_icon(id);
                    push((Message){.event={.kind=BM_MAIL_OPEN, .key=(int64_t)id - 1}});
                } else if (l == NIN_BALLOONTIMEOUT || l == NIN_BALLOONHIDE) remove_mail_icon(id);
                return 0;
            }
            if (l == NIN_BALLOONUSERCLICK || l == WM_LBUTTONUP) {
                if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
                SetForegroundWindow(h);
                remove_alert();
            } else if (l == NIN_BALLOONTIMEOUT || l == NIN_BALLOONHIDE) remove_alert();
            return 0;
        case WM_NCCALCSIZE:
            if (w && IsZoomed(h)) {
                MONITORINFO m = {.cbSize=sizeof(m)};
                if (GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &m))
                    ((NCCALCSIZE_PARAMS *)l)->rgrc[0] = m.rcWork;
            }
            return 0;
        case WM_NCHITTEST: return nonclient(h, l);
        case WM_GETMINMAXINFO: {
            MINMAXINFO *limits = (MINMAXINFO *)l;
            limits->ptMinTrackSize = (POINT){px(560), px(420)};
            return 0;
        }
        case WM_DPICHANGED: {
            bm_dpi = HIWORD(w);
            const RECT *r = (RECT *)l;
            SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            resize(h);
            return 0;
        }
        case WM_SETTINGCHANGE: case WM_THEMECHANGED: case WM_DWMCOMPOSITIONCHANGED:
            last_appearance = -1;
            accessibility();
            simple(BM_APPEARANCE);
            return 0;
        case WM_ENTERSIZEMOVE:
            live_resize.tracking = true;
            live_resize.last = (Input){0};
            return 0;
        case WM_EXITSIZEMOVE:
            live_resize.tracking = false;
            resize(h);
            return 0;
        case WM_SIZE: if (w != SIZE_MINIMIZED) resize(h); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT paint;
            HDC dc = BeginPaint(h, &paint);
            bm_blit(dc);
            EndPaint(h, &paint);
            return 0;
        }
        case WM_SETCURSOR:
            if (LOWORD(l) == HTCLIENT) { SetCursor(cursor); return TRUE; }
            break;
        case WM_MOUSEMOVE:
            if (!tracking) {
                TRACKMOUSEEVENT t = {sizeof(t), TME_LEAVE, h, 0};
                tracking = TrackMouseEvent(&t) != 0;
            }
            pointer(BM_MOVE, l, 0);
            return 0;
        case WM_MOUSELEAVE:
            tracking = false;
            push((Message){.event={.kind=BM_MOVE,.x=-1,.y=-1}});
            return 0;
        case WM_MOUSEHWHEEL:
            pointer(BM_HORIZONTAL, l, GET_WHEEL_DELTA_WPARAM(w));
            return 0;
        case WM_MOUSEWHEEL: {
            wheel_remainder -= GET_WHEEL_DELTA_WPARAM(w) * 55;
            int delta = wheel_remainder / WHEEL_DELTA;
            wheel_remainder %= WHEEL_DELTA;
            if (delta) pointer(BM_WHEEL, l, delta);
            return 0;
        }
        case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
            SetFocus(h);
            SetCapture(h);
            pointer(kind == WM_LBUTTONDBLCLK ? BM_DOUBLE : BM_PRIMARY, l, 0);
            return 0;
        case WM_LBUTTONUP:
            if (GetCapture() == h) ReleaseCapture();
            pointer(BM_RELEASE, l, 0);
            return 0;
        case WM_RBUTTONDOWN: pointer(BM_SECONDARY, l, 0); return 0;
        case WM_SYSKEYUP: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_KEYDOWN: {
            int flags = mods();
            if (recording_keys && (w == VK_SHIFT || w == VK_MENU || w == VK_CONTROL)) {
                push((Message){.event={.kind=BM_MODIFIERS, .mods=flags}});
                return 0;
            }
            if (kind == WM_KEYUP || kind == WM_SYSKEYUP) break;
            if (kind == WM_SYSKEYDOWN && w == VK_F4) break;
            int key = special_key(w, flags);
            if (kind == WM_SYSKEYDOWN && w >= '1' && w <= '5' && (flags & BM_ALT)) key = (int)w;
            if (!key && kind == WM_SYSKEYDOWN) break;
            if (key == BM_MENU) flags &= ~BM_SHIFT;
            if (key) push((Message){.event={.kind=BM_KEY, .key=key, .mods=flags,
                                          .delta=(l & (1L << 30)) ? -1 : 0}});
            return 0;
        }
        case WM_CHAR: typed((wchar_t)w); return 0;
        case WM_SETFOCUS: case WM_KILLFOCUS: surrogate = 0; break;
        case WM_ACTIVATE:
            push((Message){.event={.kind=BM_ACTIVATION, .key=LOWORD(w) != WA_INACTIVE}});
            break;
        case BM_NOTIFY: simple(BM_WAKE); return 0;
        case WM_DROPFILES: {
            HDROP files = (HDROP)w;
            POINT client;
            if (!file_target.registered && DragQueryPoint(files, &client) &&
                drop_inside(logical(client.x), logical(client.y))) shell_paths(files);
            DragFinish(files);
            return 0;
        }
        case WM_PASTE: simple(BM_TEXT); return 0;
        case WM_CLOSE: simple(BM_QUIT); return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, kind, w, l);
}

int32_t bm_window(int64_t width, int64_t height) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HINSTANCE owner = GetModuleHandleW(NULL);
    HICON icon = LoadIconW(owner, MAKEINTRESOURCEW(1));
    cursor = LoadCursorW(NULL, IDC_ARROW);
    WNDCLASSEXW cls = {.cbSize=sizeof(cls), .style=CS_DBLCLKS, .lpfnWndProc=window_proc,
                        .hInstance=owner, .hIcon=icon, .hIconSm=icon, .hCursor=cursor, .lpszClassName=L"Boltmail"};
    if (!RegisterClassExW(&cls)) return 0;
    bm_dpi = (int)GetDpiForSystem();
    if (bm_dpi <= 0) bm_dpi = 96;
    RECT r = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &r, 0);
    int w = px(width), h = px(height);
    if (w > r.right - r.left - px(36)) w = r.right - r.left - px(36);
    if (h > r.bottom - r.top - px(48)) h = r.bottom - r.top - px(48);
    bm_hwnd = CreateWindowExW(WS_EX_APPWINDOW, cls.lpszClassName, L"Boltmail", WS_OVERLAPPEDWINDOW,
        (r.left + r.right - w) / 2, (r.top + r.bottom - h) / 2, w, h, NULL, NULL, owner, NULL);
    if (!bm_hwnd) return 0;
    int dpi = (int)GetDpiForWindow(bm_hwnd);
    if (dpi > 0) bm_dpi = dpi;
    accessibility();
    int round = 2;
    DwmSetWindowAttribute(bm_hwnd, 33, &round, sizeof(round));
    bm_set_waker(notify);
    ShowWindow(bm_hwnd, SW_SHOWNORMAL);
    UpdateWindow(bm_hwnd);
    resize(bm_hwnd);
    return 1;
}

static size_t read_clipboard(BUFFER(out)) {
    if (!OpenClipboard(bm_hwnd)) return 0;
    HANDLE clip = GetClipboardData(CF_UNICODETEXT);
    const wchar_t *s = clip ? GlobalLock(clip) : NULL;
    int n = 0;
    if (s) {
        size_t cap = GlobalSize(clip) / sizeof(*s);
        size_t len = 0;
        while (len < cap && len <= out_len && s[len]) len++;
        if (len < cap && len <= out_len)
            n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s, (int)len, (char *)out, (int)out_len, NULL, NULL);
        GlobalUnlock(clip);
    }
    CloseClipboard();
    return (size_t)n;
}

static void wait_for_input(Input *event, BUFFER(text), int64_t timeout) {
    start_file_drops();
    int64_t deadline = bm_millis() + (timeout > 0 ? timeout : 0);
    MSG message;
    while (!count) {
        if (drop_event(event, text, text_len)) return;
        while (!count && PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) { simple(BM_QUIT); break; }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (count) break;
        int64_t now = bm_millis();
        if (now >= deadline) { simple(BM_TIMEOUT); break; }
        DWORD result = MsgWaitForMultipleObjectsEx(0, NULL, (DWORD)(deadline - now), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (result == WAIT_TIMEOUT || result == WAIT_FAILED) {
            simple(result == WAIT_TIMEOUT ? BM_TIMEOUT : BM_WAKE);
            break;
        }
    }
    Message m = ring[head];
    head = (head + 1) % CAPACITY;
    --count;
    *event = m.event;
    if (event->kind == BM_TEXT) event->length = (int64_t)read_clipboard(text, text_len);
    else if (event->length > 0) event->length = (int64_t)copy_out(text, text_len, m.bytes, (size_t)event->length);
}

void bm_next(Input *event, BUFFER(text), int64_t timeout, uint64_t owner) {
    live_resize.owner = owner;
    wait_for_input(event, text, text_len, timeout);
    live_resize.owner = 0;
}

void bm_command(int64_t cmd) {
    switch (cmd) {
        case BM_RECORD_START: case BM_RECORD_END: recording_keys = cmd == BM_RECORD_START; break;
        case BM_MINIMIZE: ShowWindow(bm_hwnd, SW_MINIMIZE); break;
        case BM_MAXIMIZE: ShowWindow(bm_hwnd, IsZoomed(bm_hwnd) ? SW_RESTORE : SW_MAXIMIZE); break;
        case BM_DRAG: {
            ReleaseCapture();
            POINT p;
            GetCursorPos(&p);
            SendMessageW(bm_hwnd, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(p.x, p.y));
            break;
        }
        case BM_PASTE: simple(BM_TEXT); break;
        case BM_FOCUS:
            if (IsIconic(bm_hwnd)) ShowWindow(bm_hwnd, SW_RESTORE);
            SetForegroundWindow(bm_hwnd);
            SetFocus(bm_hwnd);
            break;
        case BM_BEEP: MessageBeep(MB_OK); break;
    }
}

void bm_cursor(int64_t style) {
    cursor = LoadCursorW(NULL, style == 1 ? IDC_HAND : style == 2 ? IDC_IBEAM :
        style == 3 ? IDC_SIZEALL : style == 4 ? IDC_SIZENS : style == 5 ? IDC_SIZEWE : IDC_ARROW);
    SetCursor(cursor);
}

static DWORD private_sequence;

static int32_t copy_to_clipboard(SLICE(text), bool sensitive) {
    if (!text_len || text_len > INT_MAX) return 0;
    bool ok = false;
    wchar_t *s = wide((const char *)text, (int)text_len);
    if (!s) return 0;
    size_t bytes = (wcslen(s) + 1) * sizeof(*s);
    HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, bytes);
    void *p = data ? GlobalLock(data) : NULL;
    if (p) {
        memcpy(p, s, bytes);
        GlobalUnlock(data);
        if (OpenClipboard(bm_hwnd)) {
            EmptyClipboard();
            private_sequence = 0;
            if (sensitive) {
                UINT format = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
                HGLOBAL marker = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DWORD));
                if (!format || !marker || !SetClipboardData(format, marker)) {
                    if (marker) GlobalFree(marker);
                    CloseClipboard();
                    goto done;
                }
            }
            if (SetClipboardData(CF_UNICODETEXT, data)) { data = NULL; ok = true; }
            if (ok && sensitive) private_sequence = GetClipboardSequenceNumber();
            CloseClipboard();
        }
    }
done:
    if (data) GlobalFree(data);
    if (sensitive) SecureZeroMemory(s, bytes);
    free(s);
    return ok;
}

void bm_copy(SLICE(text)) { copy_to_clipboard(text, text_len, false); }
int32_t bm_private_copy(SLICE(text)) { return copy_to_clipboard(text, text_len, true); }
void bm_expire_copy(void) {
    if (!private_sequence || !OpenClipboard(bm_hwnd)) return;
    if (GetClipboardOwner() == bm_hwnd && private_sequence == GetClipboardSequenceNumber()) EmptyClipboard();
    private_sequence = 0;
    CloseClipboard();
}

int32_t bm_open(SLICE(url)) {
    if (url_len < 9 || url_len > 16384 || memcmp(url,"https://",8)) return 0;
    wchar_t *s = wide((const char *)url, (int)url_len);
    if (!s) return 0;
    intptr_t rc = (intptr_t)ShellExecuteW(bm_hwnd, L"open", s, NULL, NULL, SW_SHOWNORMAL);
    free(s);
    return rc > 32;
}

size_t bm_choose(int32_t save, SLICE(name), BUFFER(output)) {
    wchar_t path[4096] = {0};
    if (save && name_len && name_len < 512)
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)name, (int)name_len, path, 512);
    OPENFILENAMEW dialog = {.lStructSize=sizeof(OPENFILENAMEW), .hwndOwner=bm_hwnd,
        .lpstrFile=path, .nMaxFile=4096, .lpstrFilter=L"All files\0*.*\0\0", .nFilterIndex=1,
        .Flags=OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_DONTADDTORECENT |
               (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST)};
    if (!(save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog))) return 0;
    return (size_t)WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path, (int)wcslen(path),
                                       (char *)output, (int)output_len, NULL, NULL);
}

void bm_close(void) {
    stop_file_drops();
    bm_mail_enable(0);
    remove_alert();
    bm_set_waker(NULL);
    bm_free_drawing();
    DestroyWindow(bm_hwnd);
}
