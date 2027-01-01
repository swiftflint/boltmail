// Opaque, worker-owned byte streams. Blood owns all mail protocols,
// STARTTLS sequencing, request framing, credentials and response parsing.
#include "network.h"
#ifdef _WIN32
#include <ws2tcpip.h>
#define SECURITY_WIN32
#include <security.h>
#include <schannel.h>
#define BM_SOCKET_IO
static _Thread_local struct MailTLS *tls;
static _Thread_local struct {
    bool idling;
    uint64_t deadline;
    size_t cursor, end;
    char input[16384];
} stream;
static bool imap_live(struct Job *j) {
    return !atomic_load(&j->cancelled) && GetTickCount64() < stream.deadline;
}
static int imap_timeout(void) { return 200; }
#include "gmail_schannel.h"
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <pthread.h>
#ifdef __APPLE__
#include <Security/SecureTransport.h>
#else
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#endif
#endif

struct Peer {
    struct Job *job;
    char host[254];
    bool secure;
#ifdef _WIN32
    struct MailTLS *session;
    size_t at, end;
    char pending[16384];
#else
    int fd;
    uint64_t deadline;
#ifdef __APPLE__
    SSLContextRef ssl;
#else
    SSL *ssl;
#endif
#endif
};

#ifndef _WIN32
static uint64_t clock_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000ULL + ts.tv_nsec / 1000000;
}
static bool ready(struct Peer *p, short events) {
    struct pollfd fd = { .fd=p->fd, .events=events };
    while (!atomic_load(&p->job->cancelled) && clock_ms() < p->deadline) {
        int n = poll(&fd, 1, 200);
        if (n > 0) return (fd.revents & events) != 0;
        if (n < 0 && errno != EINTR) break;
    }
    return false;
}
static ssize_t transfer(struct Peer *p, void *data, size_t n, bool writing) {
    for (;;) {
        ssize_t got = writing ? send(p->fd,data,n,0) : recv(p->fd,data,n,0);
        if (got >= 0) return got;
        if (errno == EINTR) continue;
        if ((errno != EAGAIN && errno != EWOULDBLOCK) || !ready(p,writing ? POLLOUT : POLLIN)) return -1;
    }
}
#ifdef __APPLE__
static OSStatus secure_read(SSLConnectionRef ref, void *data, size_t *n) {
    ssize_t got = transfer((struct Peer *)ref, data, *n, false);
    bool partial = got > 0 && (size_t)got < *n;
    *n = got > 0 ? (size_t)got : 0;
    return got <= 0 ? errSSLClosedAbort : partial ? errSSLWouldBlock : noErr;
}
static OSStatus secure_write(SSLConnectionRef ref, const void *data, size_t *n) {
    ssize_t got = transfer((struct Peer *)ref, (void *)data, *n, true);
    bool partial = got > 0 && (size_t)got < *n;
    *n = got > 0 ? (size_t)got : 0;
    return got <= 0 ? errSSLClosedAbort : partial ? errSSLWouldBlock : noErr;
}
#else
static bool ssl_wait(struct Peer *p, int code) {
    int error = SSL_get_error(p->ssl, code);
    return error == SSL_ERROR_WANT_READ ? ready(p, POLLIN) :
           error == SSL_ERROR_WANT_WRITE && ready(p, POLLOUT);
}
#endif
#endif

void bm_socket_close(uint64_t handle) {
    struct Peer *p = (struct Peer *)(uintptr_t)handle;
    if (!p) return;
#ifdef _WIN32
    tls = p->session;
    imap_disconnect();
    wipe(stream.input,sizeof stream.input);
#else
#ifdef __APPLE__
    if (p->ssl) CFRelease(p->ssl);
#else
    SSL_free(p->ssl);
#endif
    if (p->fd >= 0) close(p->fd);
#endif
    wipe((char *)p,sizeof *p);
    free(p);
}

uint64_t bm_socket_open(uint64_t job, SLICE(host), int32_t port) {
    if (!job || !host_len || host_len > 253 || memchr(host,0,host_len) || port < 1 || port > 65535) return 0;
    struct Peer *p = calloc(1,sizeof *p);
    if (!p) return 0;
    p->job = (struct Job *)(uintptr_t)job;
    memcpy(p->host,host,host_len);
    char service[8];
    snprintf(service,sizeof service,"%d",port);
#ifdef _WIN32
    tls = NULL;
    stream.deadline = GetTickCount64()+20000;
    bool ok = socket_connect(p->job,p->host,service);
    p->session = tls;
    if (ok) return (uintptr_t)p;
#else
    sigset_t blocked;
    sigemptyset(&blocked);
    sigaddset(&blocked,SIGPIPE);
    pthread_sigmask(SIG_BLOCK,&blocked,NULL);
    p->fd = -1;
    struct addrinfo hints = { .ai_family=AF_UNSPEC, .ai_socktype=SOCK_STREAM }, *all=NULL;
    if (!getaddrinfo(p->host,service,&hints,&all)) {
        int tries = 0;
        for (struct addrinfo *a=all; a && ++tries<=4 && !atomic_load(&p->job->cancelled); a=a->ai_next) {
            p->fd = socket(a->ai_family,a->ai_socktype,a->ai_protocol);
            if (p->fd < 0) continue;
            p->deadline = clock_ms()+5000;
            int err = 0;
            socklen_t len = sizeof err;
            if (fcntl(p->fd,F_SETFD,FD_CLOEXEC) == 0 && fcntl(p->fd,F_SETFL,O_NONBLOCK) == 0 &&
                (!connect(p->fd,a->ai_addr,a->ai_addrlen) ||
                (errno==EINPROGRESS && ready(p,POLLOUT) && !getsockopt(p->fd,SOL_SOCKET,SO_ERROR,&err,&len) && !err))) break;
            close(p->fd);
            p->fd = -1;
        }
        freeaddrinfo(all);
        if (p->fd >= 0) return (uintptr_t)p;
    }
#endif
    bm_socket_close((uintptr_t)p);
    return 0;
}

int32_t bm_socket_secure(uint64_t handle) {
    struct Peer *p = (struct Peer *)(uintptr_t)handle;
    if (!p || p->secure || atomic_load(&p->job->cancelled)) return 0;
#ifdef _WIN32
    tls = p->session;
    stream.deadline = GetTickCount64()+20000;
    wchar_t *host = wide(p->host,-1);
    bool ok = host && imap_negotiate(p->job,host);
    free(host);
    if (!ok) return 0;
#else
    p->deadline = clock_ms()+20000;
#ifdef __APPLE__
    SSLContextRef ssl = p->ssl = SSLCreateContext(NULL,kSSLClientSide,kSSLStreamType);
    if (!ssl || SSLSetIOFuncs(ssl,secure_read,secure_write) || SSLSetConnection(ssl,p) ||
        SSLSetPeerDomainName(ssl,p->host,strlen(p->host)) ||
        SSLSetProtocolVersionMin(ssl,kTLSProtocol12)) return 0;
    OSStatus rc;
    do { rc = SSLHandshake(ssl); } while (rc==errSSLWouldBlock && clock_ms()<p->deadline);
    if (rc) return 0;
#else
    SSL_CTX *ctx = SSL_CTX_new(TLS_client_method());
    if (!ctx) return 0;
    SSL_CTX_set_verify(ctx,SSL_VERIFY_PEER,NULL);
    if (SSL_CTX_set_min_proto_version(ctx,TLS1_2_VERSION) && SSL_CTX_set_default_verify_paths(ctx)) p->ssl = SSL_new(ctx);
    SSL_CTX_free(ctx);
    if (!p->ssl || !SSL_set_fd(p->ssl,p->fd)) return 0;
    struct in_addr ip;
    if (inet_pton(AF_INET,p->host,&ip) == 1) {
        if (!X509_VERIFY_PARAM_set1_ip_asc(SSL_get0_param(p->ssl),p->host)) return 0;
    } else if (!SSL_set_tlsext_host_name(p->ssl,p->host) || !SSL_set1_host(p->ssl,p->host)) return 0;
    int rc;
    while ((rc=SSL_connect(p->ssl)) != 1) if (!ssl_wait(p,rc)) return 0;
#endif
#endif
    p->secure = true;
    return 1;
}

// A read returns one available fragment. A write accepts the entire slice.
static int64_t exchange_bytes(uint64_t handle, uint8_t *bytes, size_t len, bool write, int32_t timeout) {
    struct Peer *p = (struct Peer *)(uintptr_t)handle;
    if (!p || !len || len > 64*1024*1024 || timeout < 1 || timeout > 1500) return -1;
#ifdef _WIN32
    tls = p->session;
    stream.deadline = GetTickCount64() + timeout*1000;
#else
    p->deadline = clock_ms()+timeout*1000;
#endif
    size_t off = 0;
    while (off < len && !atomic_load(&p->job->cancelled)) {
        size_t n = len-off > 16384 ? 16384 : len-off;
        uint8_t *data = bytes+off;
#ifdef _WIN32
        if (!p->secure && write) {
            if (!imap_wire_out(p->job,(char *)data,n)) return -1;
        } else if (!p->secure) {
            int got = recv(tls->fd,(char *)data,(int)n,0);
            if (got<0 && WSAGetLastError()==WSAEWOULDBLOCK && imap_wait(p->job,POLLRDNORM)) continue;
            return got;
        } else if (write) {
            if (!imap_send(p->job,(char *)data,n)) return -1;
        } else {
            if (p->at==p->end) {
                if (!imap_read(p->job)) return tls->closed ? 0 : -1;
                p->at=0;
                p->end=stream.end;
                memcpy(p->pending,stream.input,p->end);
            }
            if (n>p->end-p->at) n=p->end-p->at;
            memcpy(data,p->pending+p->at,n);
            p->at+=n;
        }
#else
        if (!p->secure) {
            ssize_t got = transfer(p,data,n,write);
            if (got<=0) return -1;
            n=(size_t)got;
        } else {
#ifdef __APPLE__
            size_t done=0;
            OSStatus status = write ? SSLWrite(p->ssl,data,n,&done) : SSLRead(p->ssl,data,n,&done);
            if (status==errSSLWouldBlock && !done && clock_ms()<p->deadline) continue;
            if (!done) return status==errSSLClosedGraceful ? 0 : -1;
            n=done;
#else
            int got = write ? SSL_write(p->ssl,data,(int)n) : SSL_read(p->ssl,data,(int)n);
            if (got<=0) {
                if (ssl_wait(p,got)) continue;
                return !write && SSL_get_shutdown(p->ssl)&SSL_RECEIVED_SHUTDOWN ? 0 : -1;
            }
            n=(size_t)got;
#endif
        }
#endif
        if (!write) return (int64_t)n;
        off+=n;
#ifdef _WIN32
        stream.deadline = GetTickCount64() + (uint64_t)timeout*1000;
#else
        p->deadline = clock_ms() + (int64_t)timeout*1000;
#endif
    }
    return off==len ? (int64_t)len : -1;
}
int64_t bm_socket_send(uint64_t handle, SLICE(data)) {
    return exchange_bytes(handle,(uint8_t *)data,data_len,true,20);
}
int64_t bm_socket_receive(uint64_t handle, BUFFER(data), int32_t timeout) {
    return exchange_bytes(handle,data,data_len,false,timeout);
}
