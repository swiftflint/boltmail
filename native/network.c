// A dedicated, optional long-poll channel leaves the interactive queue
// free for reads and writes. The UI sleeps until a worker signals it.
#include "network.h"
#include "attachments.h"
#include "photo.h"
#include "signin_page.h"
#ifdef _WIN32
#include <ws2tcpip.h>
typedef int socklen;
#define close_socket closesocket
typedef HANDLE Worker;
static bool winsock;
#else
#include <pthread.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/mman.h>
#include <sys/select.h>
#include <fcntl.h>
#include <errno.h>
typedef socklen_t socklen;
typedef int SOCKET;
#define INVALID_SOCKET (-1)
#define close_socket close
typedef pthread_t Worker;
#endif

#include "model_process.h"

atomic_uint bm_classifier_pid;
static SOCKET listener = INVALID_SOCKET;
struct Channel { struct Job current; struct HttpSession http; Worker worker; bool active; };
// The UI owns this allowance. Each job gets a private copy before launch.
static unsigned picture_budget = BM_IMAGE_PIXELS;
void bm_picture_budget(int32_t pixels) {
    picture_budget = pixels > 0 && pixels <= BM_IMAGE_PIXELS ? (unsigned)pixels : BM_IMAGE_PIXELS;
}

static struct Channel standby, push, photos, media, previews, models, registrations, receipts;
// The UI selects one of two bounded IMAP channels. A worker only sees
// the channel captured at submission, including across account switches.
static struct Channel imap_channels[2];
static struct Channel *imap = &imap_channels[0];
void bm_imap_background(int32_t background) {
    imap = &imap_channels[background != 0];
}

// The UI owns this small pool. A worker retains the address of its Job
// (including its HTTP session and attachment handles) until collect joins
// it. Select a different channel without moving an in-flight job. Reuse
// idle lanes, so the pool grows only for simultaneous writes at a switch.
struct MailLane { struct Channel mail; struct MailLane *next; };
static struct MailLane first_mail_lane;
static struct Channel *primary = &first_mail_lane.mail;

int32_t bm_mail_lane(int32_t index) {
    if (index < 0) return 0;
    struct MailLane *lane = &first_mail_lane;
    while (index-- > 0) {
        if (!lane->next) {
            if (index != 0) return 0;
            lane->next = calloc(1, sizeof *lane);
            if (!lane->next) return 0;
        }
        lane = lane->next;
    }
    primary = &lane->mail;
    return 1;
}

typedef void (*WakeWindow)(void);
static _Atomic(WakeWindow) signal_window;
void bm_set_waker(void (*wake)(void)) { atomic_store(&signal_window, wake); }
void bm_signal_window(void) {
    WakeWindow wake = atomic_load(&signal_window);
    if (wake) wake();
}

static bool has_prefix(const char *text, const char *prefix) {
    return strncmp(text, prefix, strlen(prefix)) == 0;
}

static bool push_url(const struct Job *j) {
    const char prefix[] = "https://pubsub.googleapis.com/v1/projects/";
    const char fields[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-";
    if (!has_prefix(j->url, prefix) || strcmp(j->method, "POST") || !*j->token || *j->etag ||
        strpbrk(j->token, " \t\\")) return false;
    const char *project = j->url + sizeof(prefix) - 1;
    size_t n = strspn(project, fields);
    if (!n || n > 63 || !has_prefix(project + n, "/subscriptions/")) return false;
    const char *sub = project + n + sizeof("/subscriptions/") - 1;
    n = strspn(sub, fields);
    return n >= 3 && n <= 255 && !strcmp(sub + n, j->kind == PUBSUB_PULL ? ":pull" : ":acknowledge");
}

static bool photo_request(const struct Job *j) {
    if (*j->etag || j->body_len || strcmp(j->method, "GET") || strlen(j->url) > 4096 ||
        strpbrk(j->url, "@#") || strstr(j->url, "/../") || strstr(j->url, "/./")) return false;
    for (const unsigned char *p = (const unsigned char *)j->url; *p; ++p) {
        if (*p <= 32 || *p > 126) return false;
    }
    if (j->kind == PHOTO_DIRECTORY) {
        return *j->token && !strpbrk(j->token, " \t\\") &&
               (!strcmp(j->url, "https://openidconnect.googleapis.com/v1/userinfo") ||
                has_prefix(j->url, "https://people.googleapis.com/v1/people/me/connections?") ||
                has_prefix(j->url, "https://people.googleapis.com/v1/otherContacts?"));
    }
    if (*j->token) return false;
    if (j->kind == PHOTO_BRAND) {
        if (has_prefix(j->url, "https://img.logo.dev/")) return true;
        static const char prefix[] = "https://a.favicon.im/";
        if (!has_prefix(j->url, prefix)) return false;
        const char *domain = j->url + sizeof(prefix) - 1;
        size_t length = strspn(domain, "abcdefghijklmnopqrstuvwxyz0123456789.-");
        return length >= 4 && length <= 253 && domain[0] != '.' && domain[length-1] != '.' &&
               memchr(domain, '.', length) && !strstr(domain, "..") &&
               !strcmp(domain + length, "?larger=true&throw-error-on-404=true");
    }
    if (has_prefix(j->url, "https://gravatar.com/avatar/")) return true;
    if (!has_prefix(j->url, "https://lh") || j->url[10] < '1' || j->url[10] > '9') return false;
    return has_prefix(j->url + 11, ".googleusercontent.com/") || has_prefix(j->url + 11, ".ggpht.com/");
}

// An explicit per-message consent can issue only an anonymous HTTPS GET.
// Final addresses are checked again at socket creation, after DNS resolution.
static bool image_request(const struct Job *j) {
    if (*j->token || *j->etag || j->body_len || strcmp(j->method, "GET") ||
        !has_prefix(j->url, "https://") || strlen(j->url) > 2048) return false;
    const char *host = j->url + 8;
    size_t n = strcspn(host, "/");
    if (n < 3 || n > 253 || host[0] == '.' || host[n-1] == '.' ||
        !memchr(host, '.', n) || strspn(host, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-.") != n)
        return false;
    for (const unsigned char *p = (const unsigned char *)host; *p; ++p) {
        if (*p <= 32 || *p > 126 || *p == '#' || *p == '"' || *p == '@') return false;
    }
    return true;
}

// No cookies, OAuth credentials or redirects on this channel. Setup only
// goes to the built-in service. Existing single-owner relays can check v1.
// A fixed endpoint and fixed operations, never an IMAP command string.
// Only the initial connection carries a SASL response. Each subsequent
// request must name the same short-lived connection.
static bool imap_request(const struct Job *j) {
    if (strcmp(j->url, "imaps://imap.gmail.com:993") || strlen(j->etag) != 43 ||
        strspn(j->etag, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") != 43 ||
        strlen(j->body) != j->body_len || j->body_len > 1024) return false;
    if (!strcmp(j->method, "LIST") || !strcmp(j->method, "IDLE"))
        return !j->body_len && *j->token &&
            strspn(j->token, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=") == strlen(j->token);
    if (*j->token) return false;
    if (!strcmp(j->method, "DISCONNECT")) return !j->body_len;
    if (!strcmp(j->method, "EXAMINE")) {
        for (size_t i = 0; i < j->body_len; ++i)
            if ((unsigned char)j->body[i] < 32 || (unsigned char)j->body[i] > 126) return false;
        return j->body_len > 0;
    }
    if (strcmp(j->method, "FETCH") || j->body_len > 21 ||
        strspn(j->body, "0123456789:") != j->body_len) return false;
    char *next;
    unsigned long long first = strtoull(j->body, &next, 10);
    if (!first || *next != ':') return false;
    unsigned long long last = strtoull(next + 1, &next, 10);
    return !*next && last <= UINT32_MAX && last >= first && last - first < 500;
}

static bool receipt_request(const struct Job *j) {
    if (*j->token || *j->etag || !j->body_len || j->body_len > 2048 || strlen(j->body) != j->body_len ||
        strcmp(j->method, "POST") || !has_prefix(j->url, "https://")) return false;
    if (!strcmp(j->url, "https://receipts.boltmail.invalid/v2/connect") ||
        !strcmp(j->url, "https://receipts.boltmail.invalid/v2/check")) return true;
    const char *host = j->url + 8;
    size_t n = strspn(host, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-.");
    return n >= 3 && n <= 253 && host[0] != '.' && host[n-1] != '.' && memchr(host, '.', n) &&
           !strcmp(host + n, "/v1/check");
}

static bool allowed(const struct Job *j) {
    if (j->kind == CLIENT_SETUP) return client_setup_allowed(j);
    if (j->kind == MODEL_LOCAL) return local_model_allowed(j);
    if (strpbrk(j->token, "\r\n") || strpbrk(j->etag, "\r\n") ||
        strpbrk(j->url, "\r\n\\ ") || strlen(j->url) > 16384) return false;
    switch (j->kind) {
        case MODEL_OPENAI: case MODEL_ANTHROPIC: case MODEL_GEMINI:
            return !strcmp(j->method, "POST") && !*j->etag && *j->token &&
                   !strpbrk(j->token, " \t\\") && strlen(j->token) <= 1024 &&
                   j->body_len > 0 && j->body_len <= 16384 &&
                   !strcmp(j->url, j->kind == MODEL_OPENAI ? "https://api.openai.com/v1/responses" :
                                    j->kind == MODEL_GEMINI ? "https://generativelanguage.googleapis.com/v1beta/interactions" :
                                                            "https://api.anthropic.com/v1/messages");
        case PUBSUB_PULL: case PUBSUB_ACK: return push_url(j);
        case PHOTO_DIRECTORY: case PHOTO_PERSON: case PHOTO_BRAND: return photo_request(j);
        case MAIL_IMAGE: return image_request(j);
        case OPEN_RECEIPTS: return receipt_request(j);
        case GMAIL_IMAP: return imap_request(j);
        case PROVIDER: case PROVIDER_UPLOAD: case PROVIDER_DOWNLOAD: case PROVIDER_CONTACTS:
            if (!strcmp(j->method,"IDLE")) return j->kind == PROVIDER && !strcmp(j->url,"mailbox:idle") && !j->body_len;
            return *j->token == '{' && j->body_len <= BM_UPLOAD_LIMIT &&
                   (!strcmp(j->method,"GET") || !strcmp(j->method,"POST") ||
                    !strcmp(j->method,"PATCH") || !strcmp(j->method,"PUT") || !strcmp(j->method,"DELETE"));
        case STAGED_PREVIEW: case BYTE_PREVIEW:
            return !*j->url && !*j->token && !*j->etag &&
                   (!strcmp(j->method, "THUMB") || !strcmp(j->method, "VIEW") || !strcmp(j->method, "TEXT")) &&
                   j->body_len > 0 && j->body_len <= (j->kind == STAGED_PREVIEW ? 56 : BM_PREVIEW_LIMIT);
        case LOCAL_IMAGE:
            return !*j->url && !*j->token && !*j->etag && !strcmp(j->method, "DECODE") &&
                   j->body_len >= 12 && j->body_len <= BM_IMAGE_BYTES;
        case GOOGLE:
            if (!strcmp(j->url, "https://openidconnect.googleapis.com/v1/userinfo"))
                return *j->token && !strcmp(j->method, "GET") && !*j->etag && !j->body_len;
            return has_prefix(j->url, "https://gmail.googleapis.com/gmail/v1/users/me/") ||
                   has_prefix(j->url, "https://www.googleapis.com/calendar/v3/");
        case TOKEN_FORM:
            return !*j->token && (!strcmp(j->url, "https://oauth2.googleapis.com/token") ||
                   (!strcmp(j->method, "POST") && !strcmp(j->url, "https://api.fastmail.com/oauth/refresh")));
        case MAIL_DOWNLOAD:
            return *j->token && !strcmp(j->method, "GET") && !*j->etag &&
                   has_prefix(j->url, "https://gmail.googleapis.com/gmail/v1/users/me/messages/") &&
                   !strstr(j->url, "..") && strstr(j->url, "/attachments/") && strstr(j->url, "?fields=size%2Cdata");
        case MAIL_UPLOAD:
            return *j->token && (!strcmp(j->method, "POST") || !strcmp(j->method, "PUT")) &&
                   has_prefix(j->url, "https://gmail.googleapis.com/upload/gmail/v1/users/me/") &&
                   !strstr(j->url, "..") && strstr(j->url, "?uploadType=multipart");
        case GMAIL_BATCH: return !strcmp(j->url, "https://gmail.googleapis.com/batch");
        case SHIPPO: return has_prefix(j->url, "https://api.goshippo.com/tracks/");
        case UNSUBSCRIBE:
            return !*j->token && !*j->etag && !strcmp(j->method, "POST") &&
                   has_prefix(j->url, "https://") && !strchr(j->url + 8, '@') &&
                   !strcmp(j->body, "List-Unsubscribe=One-Click");
        case LOOPBACK: return !*j->token && listener != INVALID_SOCKET;
    }
    return false;
}

const char *bm_content_type(int kind) {
    if (kind == TOKEN_FORM || kind == UNSUBSCRIBE) return "Content-Type: application/x-www-form-urlencoded";
    if (kind == MAIL_UPLOAD) return "Content-Type: multipart/related; boundary=boltmail_upload_01";
    if (kind == GMAIL_BATCH) return "Content-Type: multipart/mixed; boundary=boltmail_batch";
    return "Content-Type: application/json; charset=utf-8";
}

bool bm_public_v4(uint32_t ip) {
    unsigned a = ip >> 24, b = (ip >> 16) & 255;
    return a != 0 && a != 10 && a != 127 && a < 224 &&
        !(a == 100 && b >= 64 && b <= 127) && !(a == 169 && b == 254) &&
        !(a == 172 && b >= 16 && b <= 31) && !(a == 192 && (b == 0 || b == 168)) &&
        !(a == 198 && (b == 18 || b == 19)) && (ip >> 8) != 0xc63364 && (ip >> 8) != 0xcb0071;
}

// The first small JSON response fits in a single allocation. For a large
// reply, return page groups to the OS as Blood consumes them, so the two
// sides of the transfer never need two entire copies simultaneously.
enum { PAGE_GROUP = 65536, SMALL_REPLY = 4096 };

// Only a streaming chat uses this bounded, append-only allocation. No growing
// buffer to relocate under a reader, and no copy of the response block chain.
// The worker publishes complete lines. Only the UI advances taken.
struct ModelStream {
    atomic_size_t published;
    atomic_bool notified;
    size_t taken;
    uint8_t bytes[1024 * 1024];
};

static bool stream_append(struct Job *j, const uint8_t *bytes, size_t n) {
    struct ModelStream *s = j->stream;
    if (atomic_load(&j->cancelled) || n > sizeof s->bytes - j->length) return false;
    if (!n) return true;
    size_t start = j->length;
    memcpy(s->bytes + start, bytes, n);
    j->length += n;
    while (n && bytes[n - 1] != '\n') --n;
    if (n) {
        atomic_store(&s->published, start + n);
        if (!atomic_exchange(&s->notified, true)) bm_signal_window();
    }
    return true;
}
struct Response {
    struct Response *next;
    size_t used, offset, capacity;
    uint8_t data[];
};

static struct Response *new_block(bool small) {
    struct Response *block;
    if (small) block = malloc(SMALL_REPLY);
    else {
#ifdef _WIN32
        block = VirtualAlloc(NULL, PAGE_GROUP, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
#else
        block = mmap(NULL, PAGE_GROUP, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (block == MAP_FAILED) block = NULL;
#endif
    }
    if (block)
        *block = (struct Response){.capacity = (small ? SMALL_REPLY : PAGE_GROUP) - sizeof *block};
    return block;
}

static void release_head(struct Job *j) {
    struct Response *block = j->head;
    j->head = block->next;
    if (!j->head) j->tail = NULL;
    if (j->kind == TOKEN_FORM || j->kind == LOOPBACK || j->kind == OPEN_RECEIPTS || j->kind >= GMAIL_IMAP) wipe((char *)block->data, block->used);
    if (block->capacity == SMALL_REPLY - sizeof *block) free(block);
#ifdef _WIN32
    else VirtualFree(block, 0, MEM_RELEASE);
#else
    else munmap(block, PAGE_GROUP);
#endif
}

size_t bm_drain(struct Job *j, BUFFER(out)) {
    size_t written = 0;
    while (written < out_len && j->head) {
        struct Response *block = j->head;
        size_t n = block->used - block->offset;
        if (n > out_len - written) n = out_len - written;
        memcpy(out + written, block->data + block->offset, n);
        written += n;
        block->offset += n;
        j->length -= n;
        if (block->offset == block->used) release_head(j);
    }
    return written;
}

void bm_discard(struct Job *j) {
    while (j->head) release_head(j);
    j->length = 0;
}

bool bm_append(struct Job *j, const void *bytes, size_t n) {
    if (j->stream) return stream_append(j, bytes, n);
    if (j->kind == UNSUBSCRIBE) return true;
    if (j->kind == MAIL_DOWNLOAD || j->kind == PROVIDER_DOWNLOAD) return bm_download_chunk(j, bytes, n);
    const size_t limit = j->kind == OPEN_RECEIPTS ? 2048 :
                         j->kind == GMAIL_IMAP ? 4 * 1024 * 1024 :
                         j->kind >= MODEL_OPENAI ? 131072 :
                         j->kind == PUBSUB_PULL || j->kind == PUBSUB_ACK ? 65536 :
                         j->kind == MAIL_IMAGE ? BM_IMAGE_BYTES :
                         (j->kind == GOOGLE || j->kind == PROVIDER) && j->url &&
                         strstr(j->url, "/attachments/") ? 36 * 1024 * 1024 :
                         j->kind == PHOTO_DIRECTORY ? 4 * 1024 * 1024 :
                         j->kind == PHOTO_PERSON || j->kind == PHOTO_BRAND ? 131072 : 16 * 1024 * 1024;
    if (n > limit - j->length || atomic_load(&j->cancelled)) return false;
    const uint8_t *p = bytes;
    while (n) {
        if (!j->tail || j->tail->used == j->tail->capacity) {
            struct Response *next = new_block(!j->tail && n <= SMALL_REPLY - sizeof *next);
            if (!next) return false;
            if (j->tail) j->tail->next = next;
            else j->head = next;
            j->tail = next;
        }
        struct Response *block = j->tail;
        size_t space = block->capacity - block->used;
        size_t count = n < space ? n : space;
        memcpy(block->data + block->used, p, count);
        block->used += count;
        j->length += count;
        p += count;
        n -= count;
    }
    return true;
}

static void close_listener(void) {
    if (listener != INVALID_SOCKET) close_socket(listener);
    listener = INVALID_SOCKET;
}

int32_t bm_listen(void) {
    if (primary->active) return 0;
    close_listener();
#ifdef _WIN32
    WSADATA data;
    if (!winsock && WSAStartup(MAKEWORD(2, 2), &data)) return 0;
    winsock = true;
#endif
    listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == INVALID_SOCKET) return 0;
#ifndef _WIN32
    fcntl(listener, F_SETFD, FD_CLOEXEC);
    if (listener >= FD_SETSIZE) { close_listener(); return 0; }
#endif
    struct sockaddr_in local = {0};
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen n = sizeof(local);
    if (bind(listener, (struct sockaddr *)&local, n) || listen(listener, 4) ||
        getsockname(listener, (struct sockaddr *)&local, &n)) {
        close_listener();
        return 0;
    }
    return ntohs(local.sin_port);
}

static bool readable(SOCKET fd) {
    fd_set input;
    FD_ZERO(&input);
    FD_SET(fd, &input);
    struct timeval interval = {0, 250000};
    return select((int)fd + 1, &input, NULL, NULL, &interval) > 0;
}

static void return_page(SOCKET peer, bool valid) {
    // A disconnected tab must not hold up the token exchange.
#ifdef _WIN32
    DWORD timeout = 500;
#else
    struct timeval timeout = {0, 500000};
#endif
    if (setsockopt(peer, SOL_SOCKET, SO_SNDTIMEO, (const char *)&timeout, sizeof timeout)) return;
    const char *page = valid ? return_to_app : "HTTP/1.1 404 Not Found\r\nConnection: close\r\n\r\n";
    size_t left = strlen(page);
    while (left) {
#ifdef MSG_NOSIGNAL
        int sent = (int)send(peer, page, (int)left, MSG_NOSIGNAL);
#else
        int sent = (int)send(peer, page, (int)left, 0);
#endif
        if (sent <= 0) return;
        page += sent;
        left -= (size_t)sent;
    }
}

static int callback(struct Job *j) {
    time_t deadline = time(NULL) + 180;
    while (!atomic_load(&j->cancelled) && time(NULL) < deadline) {
        if (!readable(listener)) continue;
        SOCKET peer = accept(listener, NULL, NULL);
        if (peer == INVALID_SOCKET) continue;
#ifndef _WIN32
        if (peer >= FD_SETSIZE) { close_socket(peer); continue; }
#ifdef __APPLE__
        int one = 1;
        setsockopt(peer, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
#endif
        char request[8192] = {0};
        size_t used = 0;
        while (used < sizeof(request) - 1 && readable(peer) && !atomic_load(&j->cancelled)) {
            int n = (int)recv(peer, request + used, (int)(sizeof(request) - used - 1), 0);
            if (n <= 0) break;
            used += (size_t)n;
            if (strstr(request, "\r\n")) break;
        }
        bool callback_path = has_prefix(request, "GET /?") || has_prefix(request, "GET /fastmail?");
        char *end = callback_path ? strchr(request + 4, ' ') : NULL;
        bool valid = end && !strncmp(end, " HTTP/1.", 8);
        return_page(peer, valid);
        close_socket(peer);
        if (valid && bm_append(j, request + 4, (size_t)(end - request - 4))) return 200;
    }
    return -2;
}

// A separate local-only channel keeps file work out of the Gmail queue.
// Its requests can never reach the HTTP transport or carry a credential.
static int preview_file(struct Job *j) {
    size_t n = j->body_len;
    uint8_t *raw = j->kind == STAGED_PREVIEW ? bm_read_staged(j, &n) : (uint8_t *)j->body;
    int status = -3;
    if (raw && !atomic_load(&j->cancelled)) {
        if (!strcmp(j->method, "TEXT")) {
            size_t end = n < 8192 ? n : 8192;
            while (end && end < n && (raw[end] & 0xc0) == 0x80) --end;
            if (end && !memchr(raw, 0, end) && bm_append(j, raw, end)) status = 200;
        } else {
            unsigned edge = !strcmp(j->method, "THUMB") ? BM_THUMB_EDGE : BM_IMAGE_EDGE;
            j->pixels = bm_decode_file(raw, n, &j->width, &j->height, edge);
            if (j->pixels) status = 200;
        }
    }
    if (raw && j->kind == STAGED_PREVIEW) { wipe((char *)raw, n); free(raw); }
    return status;
}

#ifdef BM_BLOOD_PROVIDER
extern int32_t bm_provider(uint64_t, SLICE(method), SLICE(url), SLICE(body), SLICE(auth), SLICE(etag));
#endif

// The worker owns this job until collection. Blood receives borrowed inputs
// and uses the same bounded output and cancellation path as Google reads.
int32_t bm_wire_write(uint64_t handle, SLICE(data)) {
    return bm_append((struct Job *)(uintptr_t)handle, data, data_len);
}
int32_t bm_wire_hint(uint64_t handle) {
    struct Job *j = (struct Job *)(uintptr_t)handle;
    if (!atomic_exchange(&j->inbox_hint, true)) bm_signal_window();
    return !atomic_load(&j->cancelled);
}
void bm_wire_retry(uint64_t handle, int64_t seconds) {
    struct Job *j = (struct Job *)(uintptr_t)handle;
    if (seconds > j->retry_after && seconds <= 86400) j->retry_after = seconds;
}

static int run_provider(struct Job *j) {
#ifdef BM_BLOOD_PROVIDER
    uint8_t *wire = NULL;
    if (j->upload) {
        if (j->wire_len > BM_UPLOAD_LIMIT || !(wire = malloc(j->wire_len))) return -3;
        if (bm_upload_read(j, wire, j->wire_len) != j->wire_len) {
            wipe((char *)wire, j->wire_len);
            free(wire);
            return -5;
        }
    }
    int result = bm_provider((uintptr_t)j, (Bytes)j->method, strlen(j->method),
        (Bytes)j->url, strlen(j->url), wire ? wire : (Bytes)j->body, j->wire_len,
        (Bytes)j->token, strlen(j->token), (Bytes)j->etag, strlen(j->etag));
    if (wire) { wipe((char *)wire, j->wire_len); free(wire); }
    return result;
#else
    (void)j;
    return -4;
#endif
}

#ifdef _WIN32
static DWORD WINAPI run_job(void *ptr)
#else
static void *run_job(void *ptr)
#endif
{
    struct Job *j = ptr;
    int status = (j->kind >= PROVIDER && j->kind <= PROVIDER_CONTACTS) ? run_provider(j) :
        j->kind == CLIENT_SETUP ? client_setup(j) : j->kind == MODEL_LOCAL ? local_model(j) : j->kind == LOOPBACK ? callback(j) : j->kind == LOCAL_IMAGE ? 200 :
        j->kind == STAGED_PREVIEW || j->kind == BYTE_PREVIEW ? preview_file(j) : bm_perform(j);
    if ((j->kind == MAIL_IMAGE || j->kind == LOCAL_IMAGE) && status == 200 && !atomic_load(&j->cancelled)) {
        uint8_t *raw = (uint8_t *)j->body;
        size_t length = j->body_len;
        if (j->kind == MAIL_IMAGE) {
            length = j->length;
            raw = length ? malloc(length) : NULL;
            if (raw && bm_drain(j, raw, length) != length) status = -3;
        }
        if (status == 200) j->pixels = bm_decode_reader(raw, length, &j->width, &j->height, j->image_budget);
        if (!j->pixels) status = -3;
        if (raw && j->kind == MAIL_IMAGE) { wipe((char *)raw, length); free(raw); }
    }
    if ((j->kind == PHOTO_PERSON || j->kind == PHOTO_BRAND) && status == 200 && !atomic_load(&j->cancelled)) {
        uint8_t pixels[BM_FACE_BYTES];
        size_t length = j->length;
        uint8_t *raw = length ? malloc(length) : NULL;
        if (!raw || bm_drain(j, raw, length) != length ||
            !bm_decode_photo(raw, length, j->kind == PHOTO_BRAND, pixels) ||
            !bm_append(j, pixels, sizeof pixels)) status = -3;
        if (raw) { wipe((char *)raw, length); free(raw); }
        wipe((char *)pixels, sizeof pixels);
    }
    if (j->kind == LOOPBACK) close_listener();
    if (j->download) status = bm_finish_download(j, status);
    atomic_store(&j->status, atomic_load(&j->cancelled) ? -2 : (status ? status : -1));
    bm_signal_window();
    return 0;
}

// The Inbox listener sleeps in the OS until mail, renewal or cancellation.
// Allocate the stop handle before the thread starts, close it only after join.
static bool prepare_idle(struct Job *j) {
#ifdef _WIN32
    j->idle_stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    return j->idle_stop != NULL;
#else
    int ends[2];
    if (pipe(ends)) return false;
    j->stop_read = ends[0];
    j->stop_write = ends[1];
    return fcntl(ends[0], F_SETFD, FD_CLOEXEC) == 0 && fcntl(ends[1], F_SETFD, FD_CLOEXEC) == 0;
#endif
}

static void destroy(struct Job *j) {
#ifdef _WIN32
    if (j->idle_stop) CloseHandle(j->idle_stop);
#else
    if (j->stop_read != j->stop_write) { close(j->stop_read); close(j->stop_write); }
#endif
    bm_finish_upload(j);
    if (j->download) bm_finish_download(j, -1);
    bm_free_image(j->pixels, j->width, j->height);
    if (j->token) wipe(j->token, strlen(j->token));
    if (j->body) wipe(j->body, j->body_len);
    if (j->stream) { wipe((char *)j->stream->bytes, j->length); free(j->stream); }
    bm_discard(j);
    free(j->method); free(j->url); free(j->body); free(j->etag); free(j->token);
    *j = (struct Job){0};
}

static int32_t submit_to(struct Channel *ch, int32_t kind, SLICE(method), SLICE(url), SLICE(body), SLICE(token), SLICE(etag));

int32_t bm_submit(int32_t kind, SLICE(method), SLICE(url), SLICE(body), SLICE(token), SLICE(etag)) {
    struct Channel *ch = kind == GMAIL_IMAP || (kind == PROVIDER && method_len == 4 && !memcmp(method,"IDLE",4)) ? imap : kind == OPEN_RECEIPTS ? &receipts :
                         kind == CLIENT_SETUP ? &registrations : kind >= MODEL_OPENAI ? &models :
                         kind == PUBSUB_PULL || kind == PUBSUB_ACK ? &push :
                         kind == MAIL_IMAGE || kind == LOCAL_IMAGE ? &media :
                         kind == STAGED_PREVIEW || kind == BYTE_PREVIEW ? &previews :
                         kind >= PROVIDER_CONTACTS && kind <= PHOTO_BRAND ? &photos : primary;
    return submit_to(ch, kind, method, method_len, url, url_len, body, body_len, token, token_len, etag, etag_len);
}

// All inactive mailboxes share one bounded lane. It cannot consume, replace
// or cancel the visible mailbox's request or its OAuth loopback listener.
int32_t bm_standby_submit(int32_t kind, SLICE(method), SLICE(url), SLICE(body), SLICE(token)) {
    if (kind != GOOGLE && kind != TOKEN_FORM && kind != GMAIL_BATCH && kind != MAIL_UPLOAD &&
        kind != PROVIDER && kind != PROVIDER_UPLOAD) return 0;
    return submit_to(&standby, kind, method, method_len, url, url_len, body, body_len, token, token_len, (Bytes)"", 0);
}

static int32_t submit_to(struct Channel *ch, int32_t kind, SLICE(method), SLICE(url), SLICE(body), SLICE(token), SLICE(etag)) {
    if (ch->active || method_len > 10 || url_len > 16384 || token_len > ((kind >= PROVIDER && kind <= PROVIDER_CONTACTS) ? 32768u : 8192u) || etag_len > 1024 ||
        (ch == imap && body_len > 1024) ||
        (ch == &receipts && (body_len > 2048 || token_len || etag_len || url_len > 270)) ||
        (ch == &models && body_len > 16384) || (ch == &registrations && body_len > 43) ||
        (ch == &previews && (body_len > BM_PREVIEW_LIMIT || token_len || etag_len || url_len)) ||
        (ch == &media && (body_len > BM_IMAGE_BYTES || token_len || etag_len)) ||
        (ch == &push && body_len > 65536) || (ch == &photos && body_len != 0)) return 0;
    struct Job *j = &ch->current;
    j->kind = kind;
    j->http = &ch->http;
    j->background_imap = ch == &imap_channels[1];
    if (ch == &media) j->image_budget = picture_budget;
    j->method = copy_bytes(method, method_len);
    j->url = copy_bytes(url, url_len);
    j->body = copy_bytes(body, body_len);
    j->token = copy_bytes(token, token_len);
    j->etag = copy_bytes(etag, etag_len);
    j->wire_len = j->body_len = body_len;
    if (!j->method || !j->url || !j->body || !j->token || !j->etag || strlen(j->url) != url_len ||
        strlen(j->method) != method_len || strlen(j->token) != token_len || strlen(j->etag) != etag_len || !allowed(j) ||
        ((kind == MAIL_UPLOAD || kind == PROVIDER_UPLOAD || kind == STAGED_PREVIEW) && !bm_prepare_upload(j)) ||
        (kind == GMAIL_IMAP && !strcmp(j->method, "IDLE") && !prepare_idle(j)) ||
        ((kind == MAIL_DOWNLOAD || kind == PROVIDER_DOWNLOAD) && !bm_prepare_download(j))) {
        destroy(j);
        return 0;
    }
    if (ch == &models && kind != MODEL_LOCAL && has_prefix(j->body, "{\"stream\":true,")) {
        j->stream = malloc(sizeof *j->stream);
        if (!j->stream) { destroy(j); return 0; }
        j->stream->taken = 0;
        atomic_init(&j->stream->published, 0);
        atomic_init(&j->stream->notified, false);
    }
    ch->active = true;
#ifdef _WIN32
    ch->worker = CreateThread(NULL, 0, run_job, j, 0, NULL);
    if (ch->worker) return 1;
#else
    if (!pthread_create(&ch->worker, NULL, run_job, j)) return 1;
#endif
    ch->active = false;
    destroy(j);
    return 0;
}

void bm_cancel(void) {
    if (primary->active) atomic_store(&primary->current.cancelled, true);
    else close_listener();
}
void bm_push_cancel(void) {
    if (push.active) atomic_store(&push.current.cancelled, true);
}
static int32_t status(struct Channel *ch) { return ch->active ? atomic_load(&ch->current.status) : 0; }
static size_t collect(struct Channel *ch, BUFFER(out)) {
    if (!status(ch)) return 0;
    size_t n = bm_drain(&ch->current, out, out_len);
    if (out_len && ch->current.length) return n;
#ifdef _WIN32
    WaitForSingleObject(ch->worker, INFINITE);
    CloseHandle(ch->worker);
#else
    pthread_join(ch->worker, NULL);
#endif
    destroy(&ch->current);
    ch->active = false;
    return n;
}

void bm_standby_cancel(void) {
    if (standby.active) atomic_store(&standby.current.cancelled, true);
}
int32_t bm_standby_status(void) { return status(&standby); }
int64_t bm_standby_retry_after(void) { return status(&standby) ? standby.current.retry_after : 0; }
size_t bm_standby_size(void) { return status(&standby) ? standby.current.length : 0; }
size_t bm_standby_collect(BUFFER(out)) { return collect(&standby, out, out_len); }

void bm_imap_cancel(void) {
    struct Job *j = &imap->current;
    if (!imap->active || atomic_exchange(&j->cancelled, true)) return;
#ifdef _WIN32
    if (j->idle_stop) SetEvent(j->idle_stop);
#else
    if (j->stop_read != j->stop_write) {
        while (write(j->stop_write, "x", 1) < 0 && errno == EINTR) {}
    }
#endif
}
int32_t bm_imap_hint(void) {
    return imap->active && atomic_exchange(&imap->current.inbox_hint, false);
}
int32_t bm_imap_status(void) { return status(imap); }
size_t bm_imap_size(void) { return status(imap) ? imap->current.length : 0; }
size_t bm_imap_collect(BUFFER(out)) { return collect(imap, out, out_len); }

void bm_receipt_cancel(void) {
    if (receipts.active) atomic_store(&receipts.current.cancelled, true);
}
int32_t bm_receipt_status(void) { return status(&receipts); }
size_t bm_receipt_collect(BUFFER(out)) { return collect(&receipts, out, out_len); }

int32_t bm_registration_status(void) { return status(&registrations); }
size_t bm_registration_collect(BUFFER(out)) { return collect(&registrations, out, out_len); }
void bm_model_cancel(void) {
    if (models.active) atomic_store(&models.current.cancelled, true);
}
int32_t bm_model_status(void) { return status(&models); }
size_t bm_model_pending(void) {
    struct ModelStream *s = models.current.stream;
    if (!s || !models.active || status(&models)) return 0;
    atomic_exchange(&s->notified, false);
    size_t end = atomic_load(&s->published);
    if (!end || end <= s->taken) return 0;
    // A non-streaming response can still be valid JSON. Leave it intact.
    if (!s->taken && !strchr("edi:", s->bytes[0])) return 0;
    return end - s->taken;
}
size_t bm_model_read(BUFFER(out)) {
    struct ModelStream *s = models.current.stream;
    if (!s || !models.active || !out_len || out_len > atomic_load(&s->published) - s->taken) return 0;
    memcpy(out, s->bytes + s->taken, out_len);
    s->taken += out_len;
    return out_len;
}
size_t bm_model_size(void) {
    if (!status(&models)) return 0;
    struct ModelStream *s = models.current.stream;
    return models.current.length - (s ? s->taken : 0);
}
size_t bm_model_collect(BUFFER(out)) {
    bool aborted = models.active && atomic_load(&models.current.cancelled);
    struct ModelStream *s = models.current.stream;
    size_t n;
    if (s && status(&models)) {
        n = bm_model_size();
        if (n > out_len) n = out_len;
        if (n) memcpy(out, s->bytes + s->taken, n);
        s->taken += n;
        if (!out_len || s->taken == models.current.length) collect(&models, NULL, 0);
    } else n = collect(&models, out, out_len);
    if (aborted && !models.active) close_dialogue();
    return n;
}
void bm_model_end(void) {
    if (!models.active) close_dialogue();
}

static void cancel_program(struct Channel *ch) {
    if (!ch->active) return;
    atomic_store(&ch->current.cancelled, true);
#ifdef _WIN32
    WaitForSingleObject(ch->worker, INFINITE);
    CloseHandle(ch->worker);
#else
    pthread_join(ch->worker, NULL);
#endif
    destroy(&ch->current);
    ch->active = false;
}

void bm_close_programs(void) {
    cancel_program(&registrations);
    if (models.active && models.current.kind == MODEL_LOCAL) cancel_program(&models);
    close_dialogue();
}

int32_t bm_status(void) { return status(primary); }
int64_t bm_retry_after(void) { return bm_status() ? primary->current.retry_after : 0; }
size_t bm_size(void) { return bm_status() ? primary->current.length : 0; }
size_t bm_collect(BUFFER(out)) { return collect(primary, out, out_len); }
int32_t bm_push_status(void) { return status(&push); }
size_t bm_push_size(void) { return bm_push_status() ? push.current.length : 0; }
size_t bm_push_collect(BUFFER(out)) { return collect(&push, out, out_len); }
void bm_photo_cancel(void) {
    if (photos.active) atomic_store(&photos.current.cancelled, true);
}
int32_t bm_photo_status(void) { return status(&photos); }
int64_t bm_photo_retry_after(void) { return bm_photo_status() ? photos.current.retry_after : 0; }
size_t bm_photo_size(void) { return bm_photo_status() ? photos.current.length : 0; }
size_t bm_photo_collect(BUFFER(out)) { return collect(&photos, out, out_len); }

void bm_media_cancel(void) {
    if (media.active) atomic_store(&media.current.cancelled, true);
}
int32_t bm_media_status(void) { return status(&media); }

// Called exclusively on the window thread once the worker has published its
// result. Hand off ownership without a multi-megabyte round trip through FFI.
static uint8_t *take_image(struct Channel *ch, unsigned *w, unsigned *h) {
    int code = status(ch);
    if (!code) return NULL;
    uint8_t *pixels = NULL;
    if (code == 200) {
        *w = ch->current.width;
        *h = ch->current.height;
        pixels = ch->current.pixels;
        ch->current.pixels = NULL;
    }
    collect(ch, NULL, 0);
    return pixels;
}

uint8_t *bm_take_picture(unsigned *w, unsigned *h) { return take_image(&media, w, h); }
uint8_t *bm_take_preview(unsigned *w, unsigned *h) { return take_image(&previews, w, h); }
int32_t bm_preview_status(void) { return status(&previews); }
void bm_preview_cancel(void) {
    if (previews.active) atomic_store(&previews.current.cancelled, true);
}
size_t bm_preview_text(BUFFER(out)) { return collect(&previews, out, out_len); }
