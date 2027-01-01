// Compile as two real applications, exchange them and prove which one
// actually runs. All data, keys and installations are disposable.
#include "update.c"
#include "release_fixture.c"
#include <assert.h>

void bm_signal_window(void) {}

static int settle(void) {
    uint8_t version[24];
    int64_t last=0;
    for (unsigned i=0;i<10000;++i) {
        int state=bm_update_status(version,sizeof version);
        if (state!=CHECKING && state!=DOWNLOADING && state!=VERIFYING && state!=PREPARING) {
            if (state==AVAILABLE || state==READY) assert(*version && *version!='v' && bm_update_total()>0);
            return state;
        }
        if (state==DOWNLOADING) {
            int64_t now=bm_update_bytes();
            assert(now>=last && now<=bm_update_total());
            last=now;
        }
        test_sleep(1);
    }
    return -1;
}

int main(int argc, char **argv) {
#ifdef UPGRADED
    const char *version="0.1.1";
#else
    const char *version="0.1.0";
#endif
    assert(release_version("1.10.0")>release_version("1.9.9"));
    assert(release_version("01.2.3")==UINT64_MAX && release_version("0.1.1-rc.2")==UINT64_MAX);
    assert(bm_release_url(BM_RELEASE_CHECK) && bm_release_url("https://release-assets.githubusercontent.com/obj?token=x"));
    assert(!bm_release_url("https://updates.boltmail.invalid.evil.test/releases/"));
    assert(!bm_release_url("http://release-assets.githubusercontent.com/test"));
    assert(!bm_release_url("https://release-assets.githubusercontent.com@evil.test/test"));
    if (bm_update_boot((Bytes)version,strlen(version))) return 0;
    if (argc==1) {
        if (bm_update_start(CHECK)) settle();
        char path[4096];
        snprintf(path,sizeof path,"%s/launched",getenv("BOLTMAIL_TEST_RELEASE"));
        FILE *f=fopen(path,"wb");
        assert(f);
        fprintf(f,"%s",version);
        fclose(f);
    }
    for (int i=1;i<argc;++i) {
        int command, expected;
        assert(sscanf(argv[i],"%d=%d",&command,&expected)==2);
        if (command) {
            int accepted=bm_update_start(command);
            if (expected==-1) { assert(!accepted); continue; }
            assert(accepted);
            if (expected==-2) { test_sleep(30); break; }
            if (expected==-3) {
                assert(!bm_update_start(DOWNLOAD));
                assert(!bm_update_start(CHECK));
                assert(!bm_update_start(COMMIT));
                expected=READY;
            }
        }
        int state=settle();
        if (state!=expected) {
            fprintf(stderr,"%s gave state %d\n",argv[i],state);
            return 9;
        }
    }
    bm_update_finish();
    return 0;
}
