#pragma once
#include "release_install.h"
#ifndef _WIN32
#include <sys/file.h>
#endif

// The pending descriptor and archive travel together. A single atomic
// rename publishes verified bytes. A process lock keeps a second launch
// from cleaning up a live transfer or exchanging the same installation.
static struct {
    UpdatePath path, part;
#ifdef _WIN32
    HANDLE lock;
#else
    int lock;
#endif
    bool held;
} cache;

static bool cache_path(UpdatePath path, const char *suffix) {
    size_t n=path_length(cache.path);
    if (!n || n+strlen(suffix)+1>PATH_UNITS) return false;
    memcpy(path,cache.path,n*sizeof(FileUnit));
    do { path[n++]=(FileUnit)*suffix; } while (*suffix++);
    return true;
}

static void clear_partial(void) {
#ifdef _WIN32
    DeleteFileW(cache.part);
#else
    unlink(cache.part);
#endif
}

static bool lock_cache(void) {
    UpdatePath guard;
    if (cache.held || !bm_pending_path(cache.path) || !cache_path(guard,".lock") || !cache_path(cache.part,".part"))
        return false;
#ifdef _WIN32
    cache.lock=CreateFileW(guard,GENERIC_WRITE,0,NULL,OPEN_ALWAYS,FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if (cache.lock==INVALID_HANDLE_VALUE) return false;
#else
    cache.lock=open(guard,O_WRONLY|O_CREAT|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC,0600);
    if (cache.lock<0) return false;
    struct stat s;
    if (fstat(cache.lock,&s) || !S_ISREG(s.st_mode) || s.st_uid!=geteuid() || flock(cache.lock,LOCK_EX|LOCK_NB)) {
        close(cache.lock);
        return false;
    }
#endif
    cache.held=true;
    clear_partial();
    return true;
}

static void unlock_cache(void) {
    if (!cache.held) return;
#ifdef _WIN32
    CloseHandle(cache.lock);
#else
    close(cache.lock);
#endif
    cache.held=false;
}

static FILE *open_cache(bool create) {
    const FileUnit *file=create ? cache.part : cache.path;
#ifdef _WIN32
    HANDLE h=CreateFileW(file,create ? GENERIC_READ|GENERIC_WRITE : GENERIC_READ,FILE_SHARE_READ,NULL,
                         create ? CREATE_NEW : OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,NULL);
    if (h==INVALID_HANDLE_VALUE) return NULL;
    BY_HANDLE_FILE_INFORMATION info;
    if (GetFileType(h)!=FILE_TYPE_DISK || !GetFileInformationByHandle(h,&info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) ||
        info.nFileSizeHigh || info.nFileSizeLow>BM_ARCHIVE_MAX+BM_CHANNEL) {
        CloseHandle(h);
        return NULL;
    }
    int fd=_open_osfhandle((intptr_t)h,(create ? _O_RDWR : _O_RDONLY)|_O_BINARY|_O_NOINHERIT);
    if (fd<0) { CloseHandle(h); return NULL; }
    FILE *f=_fdopen(fd,create ? "w+b" : "rb");
    if (!f) _close(fd);
#else
    int fd=open(file,(create ? O_RDWR|O_CREAT|O_EXCL : O_RDONLY)|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK,0600);
    if (fd<0) return NULL;
    struct stat s;
    if (fstat(fd,&s) || !S_ISREG(s.st_mode) || s.st_uid!=geteuid() ||
        s.st_size>BM_ARCHIVE_MAX+BM_CHANNEL) { close(fd); return NULL; }
    FILE *f=fdopen(fd,create ? "w+b" : "rb");
    if (!f) close(fd);
#endif
    return f;
}

static bool publish_cache(void) {
#ifdef _WIN32
    return MoveFileExW(cache.part,cache.path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
#else
    return rename(cache.part,cache.path)==0;
#endif
}
