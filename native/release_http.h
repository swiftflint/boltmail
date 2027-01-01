// Deliberately separate from authenticated mail requests. Stream to a
// bounded sink, inspecting every redirect before a new connection opens.
#pragma once
#include "release.h"
#ifdef _WIN32
static int release_request(const char *url, atomic_bool *stop, BMReceive receive, void *context,
                           char next[8192]) {
    int status = -1;
    const char *host = url + 8;
    const char *path = strchr(host, '/');
    if (!path) return -1;
    wchar_t *server = wide(host, (int)(path-host)), *object = wide(path,-1);
    HINTERNET session=NULL, connection=NULL, request=NULL;
    if (!server || !object) goto done;
    session=WinHttpOpen(L"Boltmail Updater",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,NULL,NULL,0);
    if (!session) goto done;
    WinHttpSetTimeouts(session,6000,8000,20000,20000);
    connection=WinHttpConnect(session,server,INTERNET_DEFAULT_HTTPS_PORT,0);
    if (!connection) goto done;
    request=WinHttpOpenRequest(connection,L"GET",object,NULL,NULL,NULL,
                               WINHTTP_FLAG_SECURE | WINHTTP_FLAG_ESCAPE_DISABLE);
    DWORD disable = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    if (!request || !WinHttpSetOption(request,WINHTTP_OPTION_DISABLE_FEATURE,&disable,sizeof disable) ||
        !WinHttpSendRequest(request,L"Accept: application/octet-stream\r\n",(DWORD)-1,NULL,0,0,0) ||
        !WinHttpReceiveResponse(request,NULL)) goto done;
    DWORD code=0, len=sizeof code;
    if (!WinHttpQueryHeaders(request,WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,NULL,&code,&len,NULL)) goto done;
    if (code>=300 && code<400) {
        wchar_t location[8192];
        len=sizeof location;
        if (!WinHttpQueryHeaders(request,WINHTTP_QUERY_LOCATION,NULL,location,&len,NULL) ||
            !WideCharToMultiByte(CP_UTF8,0,location,-1,next,8192,NULL,NULL)) goto done;
    } else if (code==200) {
        uint8_t bytes[16384];
        while (!atomic_load(stop)) {
            DWORD n=0;
            if (!WinHttpReadData(request,bytes,sizeof bytes,&n)) goto done;
            if (!n) break;
            if (!receive(context,bytes,n)) goto done;
        }
    }
    status=(int)code;
done:
    if (request) WinHttpCloseHandle(request);
    if (connection) WinHttpCloseHandle(connection);
    if (session) WinHttpCloseHandle(session);
    free(server);
    free(object);
    return status;
}
#else
struct ReleaseRequest {
    CURL *curl;
    atomic_bool *stop;
    BMReceive receive;
    void *context;
    size_t ignored;
};

static size_t release_chunk(char *bytes, size_t size, size_t count, void *ptr) {
    struct ReleaseRequest *r=ptr;
    long status=0;
    if (atomic_load(r->stop) || !size || count>SIZE_MAX/size ||
        api.info(r->curl,CURLINFO_RESPONSE_CODE,&status) != CURLE_OK) return 0;
    size_t n=size*count;
    if (status!=200) {
        // Never feed an HTML redirect or 404 page into the archive.
        if (n>131072-r->ignored) return 0;
        r->ignored+=n;
        return n;
    }
    return r->receive(r->context,(Bytes)bytes,n) ? n : 0;
}

static int release_progress(void *stop, curl_off_t a, curl_off_t b, curl_off_t c, curl_off_t d) {
    (void)a; (void)b; (void)c; (void)d;
    return atomic_load((atomic_bool *)stop);
}

static int release_request(const char *url, atomic_bool *stop, BMReceive receive, void *context,
                           char next[8192]) {
    pthread_once(&curl_once, load_curl);
    if (!api.create) return -1;
    CURL *curl=api.create();
    if (!curl) return -1;
    struct ReleaseRequest request={curl,stop,receive,context,0};
    long status=-1;
    char *redirect=NULL;
#define SET_RELEASE(k,v) do { if (api.set(curl,(k),(v)) != CURLE_OK) goto done; } while (0)
    SET_RELEASE(CURLOPT_NOSIGNAL,1L);
    SET_RELEASE(CURLOPT_URL,url);
    SET_RELEASE(CURLOPT_FOLLOWLOCATION,0L);
    SET_RELEASE(CURLOPT_SSL_VERIFYPEER,1L);
    SET_RELEASE(CURLOPT_SSL_VERIFYHOST,2L);
    SET_RELEASE(CURLOPT_TIMEOUT,180L);
    SET_RELEASE(CURLOPT_CONNECTTIMEOUT,8L);
    SET_RELEASE(CURLOPT_LOW_SPEED_LIMIT,128L);
    SET_RELEASE(CURLOPT_LOW_SPEED_TIME,20L);
    SET_RELEASE(CURLOPT_USERAGENT,"Boltmail Updater");
    SET_RELEASE(CURLOPT_WRITEFUNCTION,release_chunk);
    SET_RELEASE(CURLOPT_WRITEDATA,&request);
    SET_RELEASE(CURLOPT_NOPROGRESS,0L);
    SET_RELEASE(CURLOPT_XFERINFOFUNCTION,release_progress);
    SET_RELEASE(CURLOPT_XFERINFODATA,stop);
    if (api.perform(curl)!=CURLE_OK || api.info(curl,CURLINFO_RESPONSE_CODE,&status)!=CURLE_OK) {
        status=-1;
        goto done;
    }
    if (status>=300 && status<400) {
        if (api.info(curl,CURLINFO_REDIRECT_URL,&redirect)!=CURLE_OK || !redirect || strlen(redirect)>=8192)
            status=-1;
        else strcpy(next,redirect);
    }
done:
    api.cleanup(curl);
    return (int)status;
#undef SET_RELEASE
}
#endif

int bm_release_get(const char *url, atomic_bool *stop, BMReceive receive, void *context) {
    char urls[2][8192];
    if (!bm_release_url(url) || strncmp(url, BM_RELEASE_ROOT, sizeof(BM_RELEASE_ROOT)-1)) return -1;
    strcpy(urls[0],url);
    for (int i=0; i<5 && !atomic_load(stop); ++i) {
        char *next=urls[1-(i&1)];
        next[0]=0;
        int code=release_request(urls[i&1],stop,receive,context,next);
        if (atomic_load(stop)) return -1;
        if (code!=301 && code!=302 && code!=303 && code!=307 && code!=308) return code;
        if (!bm_release_url(next)) return -1;
    }
    return -1;
}
