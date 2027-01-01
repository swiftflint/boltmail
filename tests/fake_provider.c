// Linked only in an isolated test build. Both services
// use an inherited socket to the test process and have no external fallback.
#include "network.h"
#include "release.h"
#include "attachments.h"
#include <errno.h>
#include <pthread.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

static pthread_mutex_t serial = PTHREAD_MUTEX_INITIALIZER, notices = PTHREAD_MUTEX_INITIALIZER;

static bool transfer(int fd, void *ptr, size_t size, bool writing) {
    for (uint8_t *p = ptr; size;) {
        ssize_t n = writing ? send(fd, p, size, MSG_NOSIGNAL) : recv(fd, p, size, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        size -= (size_t)n;
        p += n;
    }
    return true;
}

static int64_t request(struct Job *j, BUFFER(out)) {
    bool push = j->kind == PUBSUB_PULL || j->kind == PUBSUB_ACK;
    pthread_mutex_t *mutex = push ? &notices : &serial;
    const char *channel = getenv(push ? "PUSH_TEST_FD" : "PROVIDER_TEST_FD");
    if (!channel || atoi(channel) < 3) return -1;
    int fd = atoi(channel);
    uint32_t header[] = {(uint32_t)j->kind, (uint32_t)strlen(j->method), (uint32_t)strlen(j->url),
                         (uint32_t)(j->upload ? j->wire_len : j->body_len), (uint32_t)strlen(j->token), (uint32_t)strlen(j->etag)};
    char *fields[] = {j->method, j->url, j->body, j->token, j->etag};
    int32_t status;
    uint32_t n;
    int64_t result = -1;
    pthread_mutex_lock(mutex);
    if (!transfer(fd, header, sizeof header, true)) goto done;
    for (int i = 0; i < 5; i++) {
        if (i == 2 && j->upload) {
            uint8_t bytes[1301];
            size_t left = j->wire_len;
            while (left) {
                size_t n = bm_upload_read(j, bytes, sizeof bytes);
                if (!n || n > sizeof bytes || n > left || !transfer(fd, bytes, n, true)) goto done;
                left -= n;
            }
        } else if (!transfer(fd, fields[i], header[i + 1], true)) goto done;
    }
    if (!transfer(fd, &status, sizeof status, false) || !transfer(fd, &n, sizeof n, false)) goto done;
    if (j->kind >= 100 && j->kind < 109) {
        if (n <= out_len && transfer(fd, out, n, false)) result = status;
    } else {
        uint8_t bytes[8192];
        while (n) {
            uint32_t chunk = n < sizeof bytes ? n : sizeof bytes;
            if (!transfer(fd, bytes, chunk, false) || !bm_append(j, bytes, chunk)) goto done;
            n -= chunk;
        }
        result = status;
    }
done:
    pthread_mutex_unlock(mutex);
    return result;
}

#ifdef PUBLIC_DISCOVERY_PROBE
// Optional footprint test. This one constant GET is the only external request.
// The app's synthetic credentials and fixtures stay on the local socket pair.
#define bm_perform public_request
#define bm_release_get public_release_get
#include "public.c"
#undef bm_perform
#undef bm_release_get
static pthread_once_t discovery_once = PTHREAD_ONCE_INIT;
static bool discovery_ok;
static void discovery(void) {
    // Match a real transport channel, including its retained TLS session.
    static struct HttpSession session;
    struct Job get = {.http=&session, .kind=GOOGLE, .method="GET", .url="https://gmail.googleapis.com/$discovery/rest?version=v1",
                      .body="", .token="", .etag=""};
    int status = public_request(&get);
    size_t length = get.length;
    bm_discard(&get);
    fprintf(stderr, "Public Gmail discovery GET %d (%zu bytes)\n", status, length);
    discovery_ok = status == 200 && length > 1024;
}
#endif

#ifndef BM_RELEASE_FIXTURE
int bm_release_get(const char *url, atomic_bool *stop, BMReceive receive, void *context) {
    (void)url; (void)stop; (void)receive; (void)context;
    return 404;
}
#endif

int bm_perform(struct Job *j) {
#ifdef PUBLIC_DISCOVERY_PROBE
    pthread_once(&discovery_once, discovery);
    if (!discovery_ok) return -1;
#endif
    if (j->kind == GMAIL_IMAP && !strcmp(j->method, "IDLE")) {
        const char *channel = getenv("IDLE_TEST_FD");
        if (!channel || atoi(channel) < 3) return 503;
        struct pollfd fds[] = {{.fd = atoi(channel), .events = POLLIN}, {.fd = j->stop_read, .events = POLLIN}};
        if (send(fds[0].fd, "+", 1, MSG_NOSIGNAL) != 1) return -1;
        while (poll(fds, 2, 6000) > 0) {
            if (fds[1].revents) { send(fds[0].fd, "-", 1, MSG_NOSIGNAL); return -2; }
            char b;
            if (recv(fds[0].fd, &b, 1, 0) != 1 || b != '*') return -1;
            atomic_store(&j->inbox_hint, true);
            bm_signal_window();
        }
        return -1;
    }
    return (int)request(j, NULL, 0);
}

#ifndef DISPOSABLE_KEYRING
int64_t bm_vault(int32_t op, SLICE(data), BUFFER(out)) {
    struct Job j = {.kind = 100 + op, .method = "", .url = "", .token = "", .etag = "",
                    .body = (char *)data, .body_len = data_len};
    return request(&j, out, out_len);
}
#endif
