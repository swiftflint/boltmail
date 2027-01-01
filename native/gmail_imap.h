// Included by https.c. Each channel joins its previous worker before
// launching the next command. The worker selects its own connection once,
// so foreground IDLE and inactive FETCH never share buffers or TLS state.
#pragma once

#ifdef _WIN32
#define SECURITY_WIN32
#include <security.h>
#include <schannel.h>
static uint64_t imap_now(void) { return GetTickCount64(); }
#else
#include <errno.h>
#include <poll.h>
#include <signal.h>
static uint64_t imap_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}
#endif

struct MailStream {
    char owner[44];
    uint64_t deadline;
    bool examined, can_idle, idling;
    size_t cursor, end;
    char input[16384];
};
static struct MailStream streams[2];
static _Thread_local unsigned imap_index;
#define stream streams[imap_index]

static bool imap_live(struct Job *j) {
    return !atomic_load(&j->cancelled) && imap_now() < stream.deadline;
}

static int imap_timeout(void) {
    uint64_t now = imap_now();
    return stream.deadline > now ? (int)(stream.deadline - now) : 0;
}

#ifdef _WIN32
#include "gmail_schannel.h"
#else
// The app's HTTP-only build of libcurl can still perform and verify the
// TLS handshake. CONNECT_ONLY leaves the application protocol to us.
static CURL *imap_handles[2];
static curl_socket_t imap_sockets[2];
#define imap_tls imap_handles[imap_index]
#define imap_socket imap_sockets[imap_index]
static void imap_disconnect(void) {
    if (imap_tls) api.cleanup(imap_tls);
    imap_tls = NULL;
}

static bool imap_connect(struct Job *j) {
    sigset_t blocked;
    sigemptyset(&blocked);
    sigaddset(&blocked, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &blocked, NULL);
    if (!api.send || !api.receive || !api.cleanup || !(imap_tls = api.create())) return false;
#define IMAP_OPT(name, val) if (api.set(imap_tls, name, val) != CURLE_OK) return false
    IMAP_OPT(CURLOPT_URL, "https://imap.gmail.com:993/");
    IMAP_OPT(CURLOPT_CONNECT_ONLY, 1L);
    IMAP_OPT(CURLOPT_SSL_ENABLE_ALPN, 0L);
    IMAP_OPT(CURLOPT_SSL_VERIFYPEER, 1L);
    IMAP_OPT(CURLOPT_SSL_VERIFYHOST, 2L);
    IMAP_OPT(CURLOPT_SSLVERSION, (long)CURL_SSLVERSION_TLSv1_2);
    IMAP_OPT(CURLOPT_PROXY, "");
    IMAP_OPT(CURLOPT_NOSIGNAL, 1L);
    IMAP_OPT(CURLOPT_TCP_KEEPALIVE, 1L);
    IMAP_OPT(CURLOPT_CONNECTTIMEOUT_MS, 8000L);
    IMAP_OPT(CURLOPT_TIMEOUT_MS, 10000L);
    IMAP_OPT(CURLOPT_NOPROGRESS, 0L);
    IMAP_OPT(CURLOPT_XFERINFOFUNCTION, progress);
    IMAP_OPT(CURLOPT_XFERINFODATA, j);
#undef IMAP_OPT
    return api.perform(imap_tls) == CURLE_OK &&
        api.info(imap_tls, CURLINFO_ACTIVESOCKET, &imap_socket) == CURLE_OK && imap_socket != CURL_SOCKET_BAD;
}

static bool imap_wait(struct Job *j, short events) {
    struct pollfd fds[] = { { .fd = imap_socket, .events = events }, { .fd = j->stop_read, .events = POLLIN } };
    while (imap_live(j)) {
        int n = poll(fds, stream.idling ? 2 : 1, stream.idling ? imap_timeout() : 200);
        if (n > 0) return (fds[0].revents & events) != 0 && !fds[1].revents;
        if (n < 0 && errno != EINTR) return false;
    }
    return false;
}

static bool imap_send(struct Job *j, const char *p, size_t size) {
    while (size && imap_live(j)) {
        size_t used = 0;
        CURLcode code = api.send(imap_tls, p, size, &used);
        if (code == CURLE_AGAIN && imap_wait(j, POLLOUT)) continue;
        if (code != CURLE_OK || !used) return false;
        size -= used;
        p += used;
    }
    return !size;
}

static bool imap_read(struct Job *j) {
    while (imap_live(j)) {
        size_t used = 0;
        CURLcode code = api.receive(imap_tls, stream.input, sizeof stream.input, &used);
        if (code == CURLE_AGAIN && imap_wait(j, POLLIN)) continue;
        if (code != CURLE_OK || !used) return false;
        stream.cursor = 0;
        stream.end = used;
        return true;
    }
    return false;
}
#endif

static void imap_reset(void) {
    imap_disconnect();
    wipe((char *)&stream, sizeof stream);
}

// An IDLE event is only a wake-up. Never accept message data, flags
// or a history cursor from this stream. Fold a burst into one wake.
static void imap_hint(struct Job *j) {
    if (!atomic_exchange(&j->inbox_hint, true)) bm_signal_window();
}

static bool inbox_changed(const char *line) {
    const char *number = line + 2;
    size_t n = strspn(number, "0123456789");
    return n && n <= 10 && (!strcmp(number + n, " EXISTS\r\n") || !strcmp(number + n, " EXPUNGE\r\n"));
}

// Only recognize a tagged response at the start of a protocol record.
// A header literal may contain anything, including a complete tagged OK.
// Keep incomplete data private and bounded until the tag succeeds.
static int imap_response(struct Job *j, const char *tag, bool save) {
    char line[65537];
    size_t length = 0, remaining = 0, total = 0;
    bool continuation = false;
    while (imap_live(j)) {
        if (stream.cursor == stream.end && !imap_read(j)) return -1;
        const char *bytes = stream.input + stream.cursor;
        size_t size = stream.end - stream.cursor;
        if (remaining) {
            if (size > remaining) size = remaining;
            if (save && !bm_append(j, bytes, size)) return -3;
            stream.cursor += size;
            remaining -= size;
            continue;
        }
        const char *lf = memchr(bytes, '\n', size);
        if (lf) size = (size_t)(lf - bytes) + 1;
        if (size > sizeof line - 1 - length) return -3;
        memcpy(line + length, bytes, size);
        stream.cursor += size;
        length += size;
        if (!lf) continue;
        if (length < 2 || line[length - 2] != '\r' || memchr(line, 0, length)) return -1;
        line[length] = 0;
        total += length;
        if (total > 4 * 1024 * 1024) return -3;
        if (!tag) return !strncmp(line, "* OK ", 5) ? 200 : -1;
        if (!continuation) {
            if (!strncmp(line, tag, 2) && line[2] == ' ') {
                if (!strncmp(line + 3, "OK ", 3) || !strcmp(line + 3, "OK\r\n")) return 200;
                return save ? 400 : 403;
            }
            if (line[0] == '+') {
                if (strcmp(tag, "B7") || stream.idling) return 403;
                stream.idling = true;
                stream.deadline = imap_now() + 25 * 60 * 1000;
                imap_hint(j); // reconcile the gap between sign-in and subscription
            } else {
                if (strncmp(line, "* ", 2) || !strncmp(line, "* BYE", 5)) return -1;
                if (!strcmp(tag, "B5") && !strncmp(line, "* CAPABILITY ", 13) &&
                    (strstr(line, " IDLE ") || strstr(line, " IDLE\r\n"))) stream.can_idle = true;
                if (stream.idling && inbox_changed(line)) imap_hint(j);
            }
        }
        if (save && !bm_append(j, line, length)) return -3;
        continuation = length >= 5 && line[length - 3] == '}';
        if (continuation) {
            const char *open = strrchr(line, '{');
            if (!open || open + 1 >= line + length - 3 ||
                strspn(open + 1, "0123456789") != (size_t)(line + length - 3 - (open + 1))) return -1;
            unsigned long long literal = strtoull(open + 1, NULL, 10);
            if (literal > 4 * 1024 * 1024 - total) return -3;
            total += (size_t)literal;
            remaining = (size_t)literal;
        }
        length = 0;
    }
    return -1;
}

static int imap_command(struct Job *j, const char *request) {
    if (!imap_send(j, request, strlen(request))) return -1;
    return imap_response(j, request, true);
}

static int listen_inbox(struct Job *j) {
    if (!imap_send(j, "B5 CAPABILITY\r\n", 15) || imap_response(j, "B5", false) != 200) return -1;
    if (!stream.can_idle) return 400;
    if (!imap_send(j, "B6 EXAMINE INBOX\r\n", 18) || imap_response(j, "B6", false) != 200 ||
        !imap_send(j, "B7 IDLE\r\n", 9)) return -1;
    int status = imap_response(j, "B7", false);
    if (!stream.idling || atomic_load(&j->cancelled) || imap_now() < stream.deadline)
        return status == 200 ? -1 : status;
    // Renew before the RFC 2177 inactivity deadline. A new session will
    // use the current OAuth credential and check history once connected.
    stream.idling = false;
    stream.deadline = imap_now() + 5000;
    if (!imap_send(j, "DONE\r\n", 6)) return -1;
    return imap_response(j, "B7", false);
}

static int gmail_imap(struct Job *j) {
    imap_index = j->background_imap;
    int code = -1;
    if (!strcmp(j->method, "DISCONNECT")) {
        imap_reset();
        return 200;
    }
    bool idle = !strcmp(j->method, "IDLE");
    if (idle || !strcmp(j->method, "LIST")) {
        imap_reset();
        stream.deadline = imap_now() + 20000;
        if (!imap_connect(j) || imap_response(j, NULL, false) != 200) goto done;
        char auth[8256];
        int n = snprintf(auth, sizeof auth, "B1 AUTHENTICATE XOAUTH2 %s\r\n", j->token);
        bool sent = n > 0 && n < (int)sizeof auth && imap_send(j, auth, (size_t)n);
        wipe(auth, sizeof auth);
        if (!sent || (code = imap_response(j, "B1", false)) != 200) goto done;
        if (idle) {
            wipe(j->token, strlen(j->token));
            code = listen_inbox(j);
            goto done;
        }
        memcpy(stream.owner, j->etag, sizeof stream.owner);
        code = imap_command(j, "B2 LIST \"\" \"*\"\r\n");
    } else {
        if (strcmp(stream.owner, j->etag)) goto done;
        stream.deadline = imap_now() + 20000;
        if (!strcmp(j->method, "EXAMINE")) {
            char command[2100] = "B3 EXAMINE \"";
            size_t n = strlen(command);
            for (size_t i = 0; i < j->body_len; ++i) {
                if (j->body[i] == '"' || j->body[i] == '\\') command[n++] = '\\';
                command[n++] = j->body[i];
            }
            memcpy(command + n, "\"\r\n", 4);
            code = imap_command(j, command);
            stream.examined = code == 200;
        } else if (stream.examined && !strcmp(j->method, "FETCH")) {
            // EXAMINE selects read-only, and PEEK also preserves the Seen flag.
            char command[512];
            int n = snprintf(command, sizeof command,
                "B4 FETCH %s (X-GM-MSGID X-GM-THRID X-GM-LABELS FLAGS INTERNALDATE "
                "BODY.PEEK[HEADER.FIELDS (FROM TO CC BCC SUBJECT REPLY-TO AUTO-SUBMITTED "
                "MESSAGE-ID REFERENCES IN-REPLY-TO LIST-ID LIST-UNSUBSCRIBE LIST-UNSUBSCRIBE-POST "
                "PRECEDENCE AUTHENTICATION-RESULTS DKIM-SIGNATURE CONTENT-TYPE CONTENT-CLASS "
                "X-MICROSOFT-CDO-MESSAGECLASS)])\r\n", j->body);
            if (n > 0 && n < (int)sizeof command) code = imap_command(j, command);
        }
    }
done:
    if (idle || code != 200 || atomic_load(&j->cancelled)) {
        imap_reset();
        bm_discard(j);
    }
    return code;
}

#undef stream
#undef imap_tls
#undef imap_socket
