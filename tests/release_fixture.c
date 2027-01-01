// File-backed release transport. Linked into isolated test builds only.
#include "release.h"
#ifdef _WIN32
static void test_sleep(unsigned ms) { Sleep(ms); }
#else
#include <unistd.h>
static void test_sleep(unsigned ms) { usleep(ms*1000u); }
#endif

int bm_release_get(const char *url, atomic_bool *stop, BMReceive receive, void *context) {
    const char *dir=getenv("BOLTMAIL_TEST_RELEASE");
    if (!dir || !bm_release_url(url)) return -1;
    char path[4096];
    bool check=!strcmp(url,BM_RELEASE_CHECK);
    if (!check && (strncmp(url,BM_RELEASE_ROOT "download/",sizeof(BM_RELEASE_ROOT "download/")-1) ||
        !strstr(url,"/" BM_RELEASE_FILE ".zip"))) return -1;
    snprintf(path,sizeof path,"%s/requests",dir);
    FILE *trace=fopen(path,"ab");
    if (trace) { fprintf(trace,"%s\n",url); fclose(trace); }
    snprintf(path,sizeof path,"%s/%s",dir,check ? BM_RELEASE_FILE ".update" : BM_RELEASE_FILE ".zip");
    const char *pause=getenv("BOLTMAIL_TEST_DELAY");
    unsigned ms=pause ? (unsigned)atoi(pause) : 0;
    if (check && ms) test_sleep(ms*65);
    if (getenv("BOLTMAIL_TEST_OFFLINE")) return -1;
    FILE *in=fopen(path,"rb");
    if (!in) return 404;
    size_t n;
    uint8_t bytes[8192];
    int status=200;
    while ((n=fread(bytes,1,check ? 97 : sizeof bytes,in))) {
        if (atomic_load(stop) || !receive(context,bytes,n)) { status=-1; break; }
        if (!check && ms) test_sleep(ms);
    }
    fclose(in);
    return status;
}
