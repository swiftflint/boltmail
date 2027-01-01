// Device-wide signed GitHub Releases updates. One background operation
// owns the candidate until its terminal state is published. Only the UI
// thread starts operations or commits a prepared replacement.
#include "network.h"
#include "release_cache.h"
#ifndef _WIN32
#include <pthread.h>
#endif

extern int64_t bm_millis(void);

// Keep the numbers aligned with src/updates.blood.
enum UpdateStatus {
    IDLE, CHECKING, AVAILABLE, DOWNLOADING, READY, PREPARING, PREPARED, CURRENT,
    NOT_PUBLIC, CONNECTION_FAILED, INVALID_RELEASE, STORE_FAILED, INSTALL_FAILED, VERIFYING
};
enum UpdateCommand { CHECK=1, DOWNLOAD, PREPARE, DEFER, COMMIT, ABORT_PREPARE };
static struct {
    Release candidate;
    uint64_t current;
    atomic_int state;
    atomic_bool stop;
    atomic_uint bytes;
    bool enabled, worker;
#ifdef _WIN32
    HANDLE thread;
#else
    pthread_t thread;
#endif
} updater;

static bool read_packet(FILE *file, Release *out) {
    return fread(out->packet,1,BM_CHANNEL,file)==BM_CHANNEL && release_parse(out);
}

typedef struct {
    FILE *file;
    size_t received;
    int64_t next;
    int error;
} Transfer;

static bool download_block(void *context, Bytes bytes, size_t count) {
    Transfer *transfer=context;
    Release *candidate=&updater.candidate;
    if (atomic_load(&updater.stop) || transfer->error) return false;
    size_t limit=transfer->file ? candidate->size : BM_CHANNEL;
    if (count>limit-transfer->received) {
        transfer->error=INVALID_RELEASE;
        return false;
    }
    if (!transfer->file) {
        memcpy(candidate->packet+transfer->received,bytes,count);
    } else if (fwrite(bytes,1,count,transfer->file)!=count) {
        transfer->error=STORE_FAILED;
        return false;
    }
    transfer->received+=count;
    if (transfer->file) {
        atomic_store(&updater.bytes,(unsigned)transfer->received);
        int64_t now=bm_millis();
        if (now>=transfer->next || transfer->received==limit) {
            transfer->next=now+50;
            bm_signal_window();
        }
    }
    return true;
}

static int check_release(void) {
    if (!strcmp(BM_RELEASE_TARGET,"unsupported")) return NOT_PUBLIC;
    Release *candidate=&updater.candidate;
    if (lock_cache()) {
        cleanup_previous(updater.current);
        FILE *file=open_cache(false);
        if (file) {
            bool valid=read_packet(file,candidate) && candidate->version>updater.current &&
                       read_archive(file,candidate,NULL)==UNPACK_OK;
            fclose(file);
            if (!valid) bm_save(PENDING_FILE,NULL,0);
            unlock_cache();
            if (valid) return READY;
        } else unlock_cache();
    }
    Transfer transfer={0};
    int status=bm_release_get(BM_RELEASE_CHECK,&updater.stop,download_block,&transfer);
    if (transfer.error) return transfer.error;
    if (status==404) return NOT_PUBLIC;
    if (status!=200) return CONNECTION_FAILED;
    if (transfer.received!=BM_CHANNEL || !release_parse(candidate)) return INVALID_RELEASE;
    return candidate->version>updater.current ? AVAILABLE : CURRENT;
}

static int receive_archive(FILE *file) {
    Release *candidate=&updater.candidate;
    if (fwrite(candidate->packet,1,BM_CHANNEL,file)!=BM_CHANNEL) return STORE_FAILED;
    char url[256];
    snprintf(url,sizeof url,BM_RELEASE_ROOT "download/%s/" BM_RELEASE_FILE ".zip",candidate->tag);
    Transfer transfer={.file=file};
    int status=bm_release_get(url,&updater.stop,download_block,&transfer);
    if (transfer.error) return transfer.error;
    if (status!=200 || atomic_load(&updater.stop)) return CONNECTION_FAILED;
    if (transfer.received!=candidate->size) return INVALID_RELEASE;
    atomic_store(&updater.state,VERIFYING);
    bm_signal_window();
    if (fflush(file)) return STORE_FAILED;
#ifdef _WIN32
    if (_commit(_fileno(file))) return STORE_FAILED;
#else
    if (fsync(fileno(file))) return STORE_FAILED;
#endif
    if (fseek(file,BM_CHANNEL,SEEK_SET)) return STORE_FAILED;
    return read_archive(file,candidate,NULL)==UNPACK_OK ? READY : INVALID_RELEASE;
}

static int download_release(void) {
    if (!lock_cache()) return STORE_FAILED;
    FILE *file=open_cache(true);
    int status=STORE_FAILED;
    if (file) {
        status=receive_archive(file);
        if (fclose(file) || (status==READY && !publish_cache())) status=STORE_FAILED;
        if (status!=READY) clear_partial();
    }
    unlock_cache();
    return status;
}

// Reopen and verify the exact approved descriptor and archive, including
// the bytes extracted to disk. A stale or changed cache is never installed.
static int stage_release(void) {
    if (!lock_cache()) return STORE_FAILED;
    FILE *file=open_cache(false);
    Release release={0};
    int status=INVALID_RELEASE;
    if (file) {
        if (read_packet(file,&release) && release.version>updater.current &&
            !memcmp(release.packet,updater.candidate.packet,BM_CHANNEL)) {
            status=INSTALL_FAILED;
            if (create_stage()) {
                UnpackResult result=read_archive(file,&release,create_member);
                if (result==UNPACK_OK && !verify_installation(&release)) result=UNPACK_INVALID;
                if (result==UNPACK_INVALID) status=INVALID_RELEASE;
                if (result==UNPACK_OK && !atomic_load(&updater.stop)) {
                    updater.candidate=release;
                    status=PREPARED;
                } else discard_stage();
            }
        }
        fclose(file);
    }
    if (status==INVALID_RELEASE) bm_save(PENDING_FILE,NULL,0);
    if (status!=PREPARED) unlock_cache();
    return status;
}

static bool commit_release(void) {
    bool swapped=bm_save(DEFER_MARK,NULL,0) && commit_package(updater.candidate.version);
    if (!swapped) {
        bm_save(PREVIOUS_MARK,NULL,0);
        discard_stage();
    }
    unlock_cache();
    return swapped;
}

#ifdef _WIN32
static DWORD WINAPI update_worker(LPVOID unused) {
#else
static void *update_worker(void *unused) {
#endif
    (void)unused;
    int op=atomic_load(&updater.state);
    int result=op==CHECKING ? check_release() : op==DOWNLOADING ? download_release() : stage_release();
    atomic_store(&updater.state,result);
    if (!atomic_load(&updater.stop)) bm_signal_window();
    return 0;
}

static void join_worker(void) {
    if (!updater.worker) return;
#ifdef _WIN32
    WaitForSingleObject(updater.thread,INFINITE);
    CloseHandle(updater.thread);
#else
    pthread_join(updater.thread,NULL);
#endif
    updater.worker=false;
}

// Called only on a normal desktop launch. The headless tools, MCP and
// sample mailbox never contact GitHub or consume a deferred install.
int32_t bm_update_boot(SLICE(version)) {
    char text[24]={0};
    if (updater.enabled || !version_len || version_len>=sizeof text || memchr(version,0,version_len)) return 0;
    memcpy(text,version,version_len);
    updater.current=release_version(text);
    if (updater.current==UINT64_MAX) return 0;
    updater.enabled=true;
    Release *candidate=&updater.candidate;
    if (bm_read(DEFER_MARK,candidate->packet,BM_CHANNEL)!=BM_CHANNEL ||
        !bm_save(DEFER_MARK,NULL,0) || !release_parse(candidate) || candidate->version<=updater.current) return 0;
    int status=stage_release();
    if (status==PREPARED && commit_release() && relaunch_package()) return 1;
    atomic_store(&updater.state,status==PREPARED ? INSTALL_FAILED : status);
    return 0;
}

int32_t bm_update_start(int32_t command) {
    int state=atomic_load(&updater.state);
    if (!updater.enabled || atomic_load(&updater.stop) || state==CHECKING || state==DOWNLOADING ||
        state==VERIFYING || state==PREPARING || installation.swapped) return 0;
    join_worker();
    if (state==PREPARED) {
        if (command==ABORT_PREPARE) {
            discard_stage();
            unlock_cache();
            atomic_store(&updater.state,READY);
            return 1;
        }
        if (command!=COMMIT) return 0;
        if (commit_release()) return 1;
        atomic_store(&updater.state,INSTALL_FAILED);
        return 0;
    }
    if (command==DEFER && state==READY) return bm_save(DEFER_MARK,updater.candidate.packet,BM_CHANNEL);
    if (command!=CHECK && !(command==DOWNLOAD && state==AVAILABLE) && !(command==PREPARE && state==READY))
        return 0;
    atomic_store(&updater.bytes,0);
    atomic_store(&updater.state,command==CHECK ? CHECKING : command==DOWNLOAD ? DOWNLOADING : PREPARING);
#ifdef _WIN32
    updater.thread=CreateThread(NULL,0,update_worker,NULL,0,NULL);
    updater.worker=updater.thread!=NULL;
#else
    updater.worker=pthread_create(&updater.thread,NULL,update_worker,NULL)==0;
#endif
    if (!updater.worker) atomic_store(&updater.state,STORE_FAILED);
    return updater.worker;
}

int32_t bm_update_status(BUFFER(version)) {
    int state=atomic_load(&updater.state);
    if (version_len) memset(version,0,version_len);
    if (state==AVAILABLE || state==READY || state==CURRENT) {
        const char *tag=updater.candidate.tag;
        if (*tag=='v') ++tag;
        copy_out(version,version_len,tag,strlen(tag));
    }
    return state;
}

int64_t bm_update_bytes(void) { return atomic_load(&updater.bytes); }
int64_t bm_update_total(void) {
    int state=atomic_load(&updater.state);
    return state==AVAILABLE || state==DOWNLOADING || state==VERIFYING || state==READY ?
           (int64_t)updater.candidate.size : 0;
}

void bm_update_finish(void) {
    atomic_store(&updater.stop,true);
    int state=atomic_load(&updater.state);
    // Let the OS cancel outstanding network I/O on exit. An unfinished
    // .part cannot be used and is swept on the next launch.
    if (state==CHECKING || state==DOWNLOADING || state==VERIFYING) return;
    join_worker();
    if (installation.swapped) relaunch_package();
    else if (atomic_load(&updater.state)==PREPARED) { discard_stage(); unlock_cache(); }
}
