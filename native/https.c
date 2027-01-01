#include "network.h"
#include "attachments.h"

static int gmail_imap(struct Job *j);

#ifdef _WIN32
#include <ws2tcpip.h>
#include <winhttp.h>
#ifndef WINHTTP_OPTION_RESOLUTION_HOSTNAME
#define WINHTTP_OPTION_RESOLUTION_HOSTNAME 165
#endif

// Pin untrusted requests to one checked, public address. Older Windows
// versions without resolution overrides fail closed.
static bool pin_address(HINTERNET request, const wchar_t *name) {
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data)) return false;
    ADDRINFOW hints = {0}, *addresses = NULL;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    bool ok = false;
    if (!GetAddrInfoW(name, L"443", &hints, &addresses)) {
        for (ADDRINFOW *it = addresses; it; it = it->ai_next) {
            struct sockaddr_in *address = (struct sockaddr_in *)it->ai_addr;
            if (!bm_public_v4(ntohl(address->sin_addr.s_addr))) continue;
            wchar_t ip[64];
            if (!InetNtopW(AF_INET, &address->sin_addr, ip, 64)) continue;
            ok = WinHttpSetOption(request, WINHTTP_OPTION_RESOLUTION_HOSTNAME, ip, (DWORD)((wcslen(ip) + 1) * sizeof(*ip)));
            break;
        }
        FreeAddrInfoW(addresses);
    }
    WSACleanup();
    return ok;
}

int bm_perform(struct Job *j) {
    if (j->kind == GMAIL_IMAP) return gmail_imap(j);
    wchar_t *url = wide(j->url, -1), *verb = wide(j->method, -1);
    wchar_t host[256] = {0}, path[16400] = {0};
    URL_COMPONENTS components = {0};
    components.dwStructSize = sizeof(components);
    components.lpszHostName = host;
    components.dwHostNameLength = 256;
    components.lpszUrlPath = path;
    components.dwUrlPathLength = 16400;
    HINTERNET session = NULL, connection = NULL, request = NULL;
    wchar_t *headers = NULL;
    int status = -1;
    if (!url || !verb || !WinHttpCrackUrl(url, 0, 0, &components) ||
        components.nScheme != INTERNET_SCHEME_HTTPS || components.nPort != 443) goto done;
    bool compress = j->kind == GOOGLE || j->kind == GMAIL_BATCH;
    session = WinHttpOpen(compress ? L"Boltmail/0.1 (gzip)" : L"Boltmail/0.1", (j->kind == UNSUBSCRIBE || j->kind == MAIL_IMAGE || j->kind == OPEN_RECEIPTS) ? WINHTTP_ACCESS_TYPE_NO_PROXY :
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) goto done;
    WinHttpSetTimeouts(session, 10000, 10000, 20000, 20000);
    connection = WinHttpConnect(session, host, 443, 0);
    if (!connection) goto done;
    request = WinHttpOpenRequest(connection, verb, path, NULL, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE | WINHTTP_FLAG_ESCAPE_DISABLE);
    if (!request) goto done;
    if (compress) {
        DWORD decode = WINHTTP_DECOMPRESSION_FLAG_GZIP;
        if (!WinHttpSetOption(request, WINHTTP_OPTION_DECOMPRESSION, &decode, sizeof decode)) goto done;
    }
    DWORD disable = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    if (!WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof(disable))) goto done;
    if ((j->kind == UNSUBSCRIBE || j->kind == MAIL_IMAGE || j->kind == OPEN_RECEIPTS) && !pin_address(request, host)) goto done;
    char ascii[12288];
    snprintf(ascii, sizeof(ascii), "%s\r\n%s%s%s%s%s%s",
        bm_content_type(j->kind),
        *j->token ? (j->kind == MODEL_ANTHROPIC ? "anthropic-version: 2023-06-01\r\nx-api-key: " :
                     j->kind == MODEL_GEMINI ? "x-goog-api-key: " :
                     j->kind == SHIPPO ? "Authorization: ShippoToken " : "Authorization: Bearer ") : "",
        j->token, *j->token ? "\r\n" : "", *j->etag ? "If-Match: " : "", j->etag, *j->etag ? "\r\n" : "");
    headers = wide(ascii, -1);
    wipe(ascii, sizeof(ascii));
    if (!headers || !WinHttpSendRequest(request, headers, (DWORD)-1,
        j->upload ? NULL : j->body, j->upload ? 0 : (DWORD)j->body_len, (DWORD)j->wire_len, 0)) goto done;
    if (j->upload) {
        uint8_t bytes[16384];
        size_t left = j->wire_len;
        while (left) {
            size_t n = bm_upload_read(j, bytes, sizeof bytes);
            if (!n || n > sizeof bytes || n > left) goto done;
            DWORD written = 0;
            if (!WinHttpWriteData(request, bytes, (DWORD)n, &written) || written != n) goto done;
            left -= n;
        }
    }
    if (!WinHttpReceiveResponse(request, NULL)) goto done;
    DWORD code = 0, len = sizeof(code);
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &code, &len, WINHTTP_NO_HEADER_INDEX)) goto done;
    if (code == 403 || code == 429 || code >= 500) {
        DWORD seconds = 0, size = sizeof(seconds);
        if (WinHttpQueryHeaders(request, WINHTTP_QUERY_RETRY_AFTER | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &seconds, &size, WINHTTP_NO_HEADER_INDEX)) j->retry_after = seconds;
    }
    if (j->kind != UNSUBSCRIBE) {
        uint8_t bytes[16384];
        while (!atomic_load(&j->cancelled)) {
            DWORD read = 0;
            if (!WinHttpReadData(request, bytes, sizeof(bytes), &read)) goto done;
            if (!read) break;
            if (!bm_append(j, bytes, read)) { status = -3; goto done; }
        }
    }
    status = (int)code;
done:
    if (request) WinHttpCloseHandle(request);
    if (connection) WinHttpCloseHandle(connection);
    if (session) WinHttpCloseHandle(session);
    free(url); free(verb);
    if (headers) { wipe((char *)headers, wcslen(headers) * sizeof(*headers)); free(headers); }
    return status;
}
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <curl/curl.h>
#include <pthread.h>
#include <dlfcn.h>

// Keep connections across requests. Resolve the system implementation once,
// or link the HTTP-only build produced by tools/package-linux.sh.
static pthread_once_t curl_once = PTHREAD_ONCE_INIT;
static struct {
    __typeof__(&curl_easy_init) create;
    __typeof__(&curl_easy_reset) reset;
    __typeof__(&curl_easy_send) send;
    __typeof__(&curl_easy_recv) receive;
    __typeof__(&curl_easy_cleanup) cleanup;
    __typeof__(&curl_easy_setopt) set;
    __typeof__(&curl_easy_getinfo) info;
    __typeof__(&curl_easy_perform) perform;
    __typeof__(&curl_slist_append) append;
    __typeof__(&curl_slist_free_all) release;
} api;

static void load_curl(void) {
#ifdef BM_LINKED_CURL
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) return;
    api.create = curl_easy_init;
    api.reset = curl_easy_reset;
    api.send = curl_easy_send;
    api.receive = curl_easy_recv;
    api.cleanup = curl_easy_cleanup;
    api.set = curl_easy_setopt;
    api.info = curl_easy_getinfo;
    api.perform = curl_easy_perform;
    api.append = curl_slist_append;
    api.release = curl_slist_free_all;
#else
#ifdef __APPLE__
    void *lib = dlopen("/usr/lib/libcurl.4.dylib", RTLD_NOW | RTLD_LOCAL);
#else
    void *lib = dlopen("libcurl.so.4", RTLD_NOW | RTLD_LOCAL);
#endif
    if (!lib) return;
    __typeof__(&curl_global_init) init = dlsym(lib, "curl_global_init");
    __typeof__(&curl_easy_init) easy = dlsym(lib, "curl_easy_init");
    api.reset = dlsym(lib, "curl_easy_reset");
    api.send = dlsym(lib, "curl_easy_send");
    api.receive = dlsym(lib, "curl_easy_recv");
    api.cleanup = dlsym(lib, "curl_easy_cleanup");
    api.set = dlsym(lib, "curl_easy_setopt");
    api.info = dlsym(lib, "curl_easy_getinfo");
    api.perform = dlsym(lib, "curl_easy_perform");
    api.append = dlsym(lib, "curl_slist_append");
    api.release = dlsym(lib, "curl_slist_free_all");
    if (!init || !easy || !api.reset || !api.set || !api.info || !api.perform || !api.append || !api.release ||
        init(CURL_GLOBAL_DEFAULT) != CURLE_OK) { dlclose(lib); return; }
    api.create = easy;
#endif
}

static size_t outgoing(char *p, size_t size, size_t count, void *ptr) {
    size_t n = bm_upload_read(ptr, (uint8_t *)p, size * count);
    return n == SIZE_MAX ? CURL_READFUNC_ABORT : n;
}

static size_t incoming(char *p, size_t size, size_t count, void *ptr) {
    return bm_append(ptr, p, size * count) ? size * count : 0;
}

static int progress(void *ptr, curl_off_t a, curl_off_t b, curl_off_t c, curl_off_t d) {
    (void)a; (void)b; (void)c; (void)d;
    return atomic_load(&((struct Job *)ptr)->cancelled) ? 1 : 0;
}

static curl_socket_t public_socket(void *unused, curlsocktype kind, struct curl_sockaddr *addr) {
    (void)unused;
    if (kind != CURLSOCKTYPE_IPCXN || addr->family != AF_INET) return CURL_SOCKET_BAD;
    struct sockaddr_in *v4 = (struct sockaddr_in *)&addr->addr;
    if (ntohs(v4->sin_port) != 443 || !bm_public_v4(ntohl(v4->sin_addr.s_addr))) return CURL_SOCKET_BAD;
    return socket(addr->family, addr->socktype, addr->protocol);
}

int bm_perform(struct Job *j) {
    pthread_once(&curl_once, load_curl);
    if (!api.create) return -4;
    if (j->kind == GMAIL_IMAP) return gmail_imap(j);
    // Primary and standby can both run the same kind of request. Only
    // collect() can release a channel, after joining its previous worker.
    if (!j->http) return -4;
    if (!j->http->easy) j->http->easy = api.create();
    CURL *curl = j->http->easy;
    if (!curl) return -4;
    api.reset(curl);
    struct curl_slist *headers = NULL;
    char auth[8300] = {0}, match[1100];
    int status = -1;
    long code = 0;
    CURLcode outcome;
#define OPTION(k, v) do { if (api.set(curl, (k), (v)) != CURLE_OK) goto done; } while (0)
#define HEADER(value) do { struct curl_slist *h = api.append(headers, (value)); if (!h) goto done; headers = h; } while (0)
    OPTION(CURLOPT_NOSIGNAL, 1L);
    OPTION(CURLOPT_URL, j->url);
    OPTION(CURLOPT_CONNECTTIMEOUT, 10L);
    OPTION(CURLOPT_TIMEOUT, j->kind == OPEN_RECEIPTS ? 10L : 30L);
    // Cap stalls separately from total time. A healthy 25 MB upload over
    // mobile broadband can easily take longer than a normal API request.
    if (j->kind == MAIL_UPLOAD || j->kind == MAIL_DOWNLOAD) {
        OPTION(CURLOPT_TIMEOUT, 600L);
        OPTION(CURLOPT_LOW_SPEED_LIMIT, 1024L);
        OPTION(CURLOPT_LOW_SPEED_TIME, 45L);
    }
    if ((j->kind >= PHOTO_DIRECTORY && j->kind <= PHOTO_BRAND) || j->kind == MAIL_IMAGE) {
        OPTION(CURLOPT_TIMEOUT, 12L);
        OPTION(CURLOPT_MAXCONNECTS, 2L);
        if (j->kind != PHOTO_DIRECTORY) HEADER("Accept: image/jpeg, image/png");
    }
    OPTION(CURLOPT_SSL_VERIFYPEER, 1L);
    OPTION(CURLOPT_SSL_VERIFYHOST, 2L);
    OPTION(CURLOPT_FOLLOWLOCATION, 0L);
    // Google requires both gzip in the user agent and Accept-Encoding.
    OPTION(CURLOPT_USERAGENT, j->kind == GOOGLE || j->kind == GMAIL_BATCH ? "Boltmail/0.1 (gzip)" : "Boltmail/0.1");
    OPTION(CURLOPT_WRITEFUNCTION, incoming);
    OPTION(CURLOPT_WRITEDATA, j);
    OPTION(CURLOPT_NOPROGRESS, 0L);
    OPTION(CURLOPT_XFERINFOFUNCTION, progress);
    OPTION(CURLOPT_XFERINFODATA, j);
    if (j->kind == UNSUBSCRIBE || j->kind == MAIL_IMAGE || j->kind == OPEN_RECEIPTS) {
        OPTION(CURLOPT_PROXY, "");
        OPTION(CURLOPT_IPRESOLVE, CURL_IPRESOLVE_V4);
        OPTION(CURLOPT_OPENSOCKETFUNCTION, public_socket);
        OPTION(CURLOPT_FRESH_CONNECT, 1L);
        OPTION(CURLOPT_FORBID_REUSE, 1L);
    } else {
        OPTION(CURLOPT_ACCEPT_ENCODING, "");
    }
    if (j->kind == MODEL_ANTHROPIC) {
        HEADER("anthropic-version: 2023-06-01");
        snprintf(auth, sizeof(auth), "x-api-key: %s", j->token);
        HEADER(auth);
    } else if (j->kind == MODEL_GEMINI) {
        snprintf(auth, sizeof(auth), "x-goog-api-key: %s", j->token);
        HEADER(auth);
    } else if (*j->token) {
        snprintf(auth, sizeof(auth), "Authorization: %s %s", j->kind == SHIPPO ? "ShippoToken" : "Bearer", j->token);
        HEADER(auth);
    }
    if (*j->etag) {
        snprintf(match, sizeof(match), "If-Match: %s", j->etag);
        HEADER(match);
    }
    if (strcmp(j->method, "GET")) {
        HEADER(bm_content_type(j->kind));
        HEADER("Expect:");
        if (j->upload) {
            OPTION(CURLOPT_UPLOAD, 1L);
            OPTION(CURLOPT_READFUNCTION, outgoing);
            OPTION(CURLOPT_READDATA, j);
            OPTION(CURLOPT_INFILESIZE_LARGE, (curl_off_t)j->wire_len);
        } else {
            OPTION(CURLOPT_POSTFIELDS, j->body);
            OPTION(CURLOPT_POSTFIELDSIZE, (long)j->body_len);
        }
        OPTION(CURLOPT_CUSTOMREQUEST, j->method);
    }
    OPTION(CURLOPT_HTTPHEADER, headers);
    outcome = api.perform(curl);
    if (outcome == CURLE_OK && api.info(curl, CURLINFO_RESPONSE_CODE, &code) == CURLE_OK) status = (int)code;
    else if (outcome == CURLE_WRITE_ERROR) status = -3;
#if LIBCURL_VERSION_NUM >= 0x074200
    if (status == 403 || status == 429 || status >= 500) {
        curl_off_t seconds = 0;
        if (api.info(curl, CURLINFO_RETRY_AFTER, &seconds) == CURLE_OK) j->retry_after = seconds;
    }
#endif
done:
    api.reset(curl);
    api.release(headers);
    wipe(auth, sizeof(auth));
    return status;
}
#endif
#include "gmail_imap.h"
#include "release_http.h"
