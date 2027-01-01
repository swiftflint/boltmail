// Windows uses the system trust store and Schannel's certificate and
// hostname validation. No custom CA, certificate exceptions or plain TCP
// fallback. Each session belongs to one worker.
#pragma once

struct MailTLS {
    SOCKET fd;
    CredHandle credentials;
    CtxtHandle context;
    SecPkgContext_StreamSizes sizes;
    bool closed;
    size_t buffered;
    unsigned char wire[65536];
};
#ifndef BM_SOCKET_IO
static struct MailTLS *mail_sessions[2];
#define tls mail_sessions[imap_index]
#endif

static void imap_disconnect(void) {
    if (!tls) return;
    if (SecIsValidHandle(&tls->context)) DeleteSecurityContext(&tls->context);
    if (SecIsValidHandle(&tls->credentials)) FreeCredentialsHandle(&tls->credentials);
    if (tls->fd != INVALID_SOCKET) closesocket(tls->fd);
    wipe((char *)tls, sizeof *tls);
    free(tls);
    tls = NULL;
    WSACleanup();
}

static bool imap_wait(struct Job *j, short events) {
    if (stream.idling) {
        WSAEVENT ready = WSACreateEvent();
        if (ready == WSA_INVALID_EVENT) return false;
        HANDLE events_to_wait[] = { j->idle_stop, ready };
        bool readable = false;
        if (!WSAEventSelect(tls->fd, ready, FD_READ | FD_CLOSE)) {
            readable = WaitForMultipleObjects(2, events_to_wait, FALSE, imap_timeout()) == WAIT_OBJECT_0 + 1;
            WSAEventSelect(tls->fd, NULL, 0);
        }
        WSACloseEvent(ready);
        return readable;
    }
    WSAPOLLFD fd = { .fd = tls->fd, .events = events };
    while (imap_live(j)) {
        int n = WSAPoll(&fd, 1, 200);
        if (n > 0) return (fd.revents & events) != 0;
        if (n < 0 && WSAGetLastError() != WSAEINTR) return false;
    }
    return false;
}

static bool imap_wire_out(struct Job *j, const char *bytes, size_t count) {
    while (count && imap_live(j)) {
        int sent = send(tls->fd, bytes, (int)count, 0);
        if (sent == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK && imap_wait(j, POLLWRNORM)) continue;
        if (sent <= 0) return false;
        bytes += sent;
        count -= (size_t)sent;
    }
    return !count;
}

static bool imap_wire_in(struct Job *j) {
    while (imap_live(j) && tls->buffered < sizeof tls->wire) {
        int n = recv(tls->fd, (char *)tls->wire + tls->buffered, (int)(sizeof tls->wire - tls->buffered), 0);
        if (n == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK && imap_wait(j, POLLRDNORM)) continue;
        if (n <= 0) return false;
        tls->buffered += (size_t)n;
        return true;
    }
    return false;
}

static bool imap_remainder(SecBuffer *parts, size_t count) {
    size_t extra = 0;
    for (size_t i = 0; i < count; ++i)
        if (parts[i].BufferType == SECBUFFER_EXTRA) extra = parts[i].cbBuffer;
    if (extra > tls->buffered) return false;
    if (extra) memmove(tls->wire, tls->wire + tls->buffered - extra, extra);
    tls->buffered = extra;
    return true;
}

static bool imap_negotiate(struct Job *j, wchar_t *host) {
    TimeStamp expiry;
    SCHANNEL_CRED cred = {0};
    cred.dwVersion = SCHANNEL_CRED_VERSION;
    cred.dwFlags = SCH_CRED_AUTO_CRED_VALIDATION | SCH_CRED_NO_DEFAULT_CREDS | SCH_USE_STRONG_CRYPTO;
    if (AcquireCredentialsHandleW(NULL, UNISP_NAME_W, SECPKG_CRED_OUTBOUND, NULL, &cred, NULL, NULL,
                                  &tls->credentials, &expiry) != SEC_E_OK) return false;
    const DWORD wanted = ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_CONFIDENTIALITY | ISC_REQ_STREAM |
                         ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT;
    bool first = true;
    while (imap_live(j)) {
        if (!first && !tls->buffered && !imap_wire_in(j)) return false;
        SecBuffer in[2] = {{(ULONG)tls->buffered, SECBUFFER_TOKEN, tls->wire}, {0}};
        SecBuffer out = {0, SECBUFFER_TOKEN, NULL};
        SecBufferDesc input = {SECBUFFER_VERSION, 2, in}, output = {SECBUFFER_VERSION, 1, &out};
        ULONG flags = 0;
        SECURITY_STATUS rc = InitializeSecurityContextW(&tls->credentials, first ? NULL : &tls->context,
            host, wanted, 0, SECURITY_NATIVE_DREP, first ? NULL : &input,
            0, &tls->context, &output, &flags, &expiry);
        bool sent = true;
        if (out.pvBuffer) {
            if (rc == SEC_E_OK || rc == SEC_I_CONTINUE_NEEDED)
                sent = imap_wire_out(j, out.pvBuffer, out.cbBuffer);
            FreeContextBuffer(out.pvBuffer);
        }
        if (!sent) return false;
        if (rc == SEC_E_INCOMPLETE_MESSAGE && !first) {
            if (!imap_wire_in(j)) return false;
            continue;
        }
        if (rc != SEC_E_OK && rc != SEC_I_CONTINUE_NEEDED) return false;
        if (!imap_remainder(in, 2)) return false;
        first = false;
        if (rc == SEC_E_OK) return (flags & ISC_RET_CONFIDENTIALITY) &&
            QueryContextAttributesW(&tls->context, SECPKG_ATTR_STREAM_SIZES, &tls->sizes) == SEC_E_OK;
    }
    return false;
}

static bool socket_connect(struct Job *j, const char *host, const char *port) {
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa)) return false;
    tls = calloc(1, sizeof *tls);
    if (!tls) { WSACleanup(); return false; }
    SecInvalidateHandle(&tls->credentials);
    SecInvalidateHandle(&tls->context);
    tls->fd = INVALID_SOCKET;
    struct addrinfo hints = { .ai_family = AF_UNSPEC, .ai_socktype = SOCK_STREAM, .ai_protocol = IPPROTO_TCP };
    struct addrinfo *all = NULL;
    if (getaddrinfo(host, port, &hints, &all)) return false;
    ULONGLONG overall = stream.deadline;
    int tries = 0;
    for (struct addrinfo *a = all; a && ++tries <= 4 && !atomic_load(&j->cancelled); a = a->ai_next) {
        ULONGLONG now = GetTickCount64();
        if (overall && now >= overall) break;
        ULONGLONG attempt = now + 5000;
        stream.deadline = overall && overall < attempt ? overall : attempt;
        tls->fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (tls->fd == INVALID_SOCKET) continue;
        u_long nonblocking = 1;
        if (ioctlsocket(tls->fd, FIONBIO, &nonblocking) == 0) {
            if (connect(tls->fd, a->ai_addr, (int)a->ai_addrlen) == 0) break;
            int err = 0, size = sizeof err;
            if (WSAGetLastError() == WSAEWOULDBLOCK && imap_wait(j, POLLWRNORM) &&
                getsockopt(tls->fd, SOL_SOCKET, SO_ERROR, (char *)&err, &size) == 0 && !err) break;
        }
        closesocket(tls->fd);
        tls->fd = INVALID_SOCKET;
    }
    stream.deadline = overall;
    freeaddrinfo(all);
    return tls->fd != INVALID_SOCKET;
}
#ifndef BM_SOCKET_IO
static bool imap_connect(struct Job *j) {
    return socket_connect(j, "imap.gmail.com", "993") && imap_negotiate(j, L"imap.gmail.com");
}
#endif

static bool imap_send(struct Job *j, const char *p, size_t size) {
    char packet[18432];
    ULONG head = tls->sizes.cbHeader, tail = tls->sizes.cbTrailer;
    if (size > tls->sizes.cbMaximumMessage || size + head + tail > sizeof packet) return false;
    memcpy(packet + head, p, size);
    SecBuffer parts[4] = {{head, SECBUFFER_STREAM_HEADER, packet}, {(ULONG)size, SECBUFFER_DATA, packet + head},
                          {tail, SECBUFFER_STREAM_TRAILER, packet + head + size}, {0}};
    SecBufferDesc msg = {SECBUFFER_VERSION, 4, parts};
    bool sent = EncryptMessage(&tls->context, 0, &msg, 0) == SEC_E_OK &&
        imap_wire_out(j, packet, parts[0].cbBuffer + parts[1].cbBuffer + parts[2].cbBuffer);
    wipe(packet, sizeof packet);
    return sent;
}

static bool imap_read(struct Job *j) {
    tls->closed = false;
    while (imap_live(j)) {
        if (!tls->buffered && !imap_wire_in(j)) return false;
        SecBuffer parts[4] = {{(ULONG)tls->buffered, SECBUFFER_DATA, tls->wire}, {0}, {0}, {0}};
        SecBufferDesc msg = {SECBUFFER_VERSION, 4, parts};
        SECURITY_STATUS rc = DecryptMessage(&tls->context, &msg, 0, NULL);
        if (rc == SEC_E_INCOMPLETE_MESSAGE) {
            if (!imap_wire_in(j)) return false;
            continue;
        }
        if (rc == SEC_I_CONTEXT_EXPIRED) {
            tls->closed = true;
            return false;
        }
        if (rc != SEC_E_OK) return false;
        stream.cursor = stream.end = 0;
        for (size_t i = 0; i < 4; ++i) {
            if (parts[i].BufferType != SECBUFFER_DATA || !parts[i].cbBuffer) continue;
            if (parts[i].cbBuffer > sizeof stream.input - stream.end) return false;
            memcpy(stream.input + stream.end, parts[i].pvBuffer, parts[i].cbBuffer);
            stream.end += parts[i].cbBuffer;
        }
        if (!imap_remainder(parts, 4)) return false;
        if (stream.end) return true;
    }
    return false;
}

#undef tls
