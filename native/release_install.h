#pragma once
#include "bridge.h"
#include <errno.h>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#include <sys/stat.h>
typedef wchar_t FileUnit;
#define SEP L'\\'
#define path_length wcslen
#define same_name(a,b) (!_wcsicmp((a),(b)))
#else
#include <fcntl.h>
#include <limits.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#include "release_mac.h"
#endif
typedef char FileUnit;
#define SEP '/'
#define path_length strlen
#define same_name(a,b) (!strcmp((a),b))
#endif
#include "release_archive.h"

enum { PATH_UNITS = 4096, PENDING_FILE = 2058, DEFER_MARK = 2059, PREVIOUS_MARK = 2060 };
typedef FileUnit UpdatePath[PATH_UNITS];
extern bool bm_pending_path(FileUnit *out);
extern int32_t bm_random(BUFFER(out));
extern int32_t bm_save(int32_t slot, SLICE(data));
extern int64_t bm_read(int32_t slot, BUFFER(out));

static struct {
    UpdatePath program, current, parent, temporary, staged;
    char nonce[25];
    bool swapped;
} installation;

static bool child_path(UpdatePath path, const FileUnit *parent, const char *relative) {
    size_t n=path_length(parent), length=strlen(relative);
    if (!n || !length || n+length+2>PATH_UNITS) return false;
    memcpy(path,parent,n*sizeof(FileUnit));
    path[n++]=SEP;
    for (size_t i=0;i<length;++i) path[n++]=relative[i]=='/' ? SEP : (FileUnit)relative[i];
    path[n]=0;
    return true;
}

static bool clean_directory(const FileUnit *path) {
#ifdef _WIN32
    DWORD attrs=GetFileAttributesW(path);
    return attrs!=INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) &&
           !(attrs & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    struct stat s;
    return !lstat(path,&s) && S_ISDIR(s.st_mode);
#endif
}

static bool remove_leaf(FileUnit *path, const FileUnit *expected) {
    size_t n=path_length(path);
    while (n && path[n-1]!=SEP) --n;
    if (n<2 || !same_name(path+n,expected)) return false;
    path[n-1]=0;
    return true;
}

// The destination is derived exclusively from the running executable.
// In particular an unpackaged build can never replace a checkout.
static bool installed_location(void) {
    FileUnit *program=installation.program;
#ifdef _WIN32
    DWORD size=GetModuleFileNameW(NULL,program,PATH_UNITS);
    if (!size || size>=PATH_UNITS-130) return false;
    DWORD attr=GetFileAttributesW(program);
    if (attr==INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
#elif defined(__APPLE__)
    char path[PATH_UNITS];
    uint32_t size=sizeof path;
    if (_NSGetExecutablePath(path,&size) || !realpath(path,program)) return false;
#else
    ssize_t n=readlink("/proc/self/exe",program,PATH_UNITS-1);
    if (n<=0 || n>=PATH_UNITS-1) return false;
    program[n]=0;
#endif
    memcpy(installation.current,program,(path_length(program)+1)*sizeof(FileUnit));
#ifndef _WIN32
    if (!remove_leaf(installation.current,"boltmail")) return false;
#ifdef __APPLE__
    if (!remove_leaf(installation.current,"MacOS") || !remove_leaf(installation.current,"Contents")) return false;
#endif
#endif
    memcpy(installation.parent,installation.current,(path_length(installation.current)+1)*sizeof(FileUnit));
#ifdef _WIN32
    if (!remove_leaf(installation.parent,L"Boltmail.exe")) return false;
#elif defined(__APPLE__)
    if (!remove_leaf(installation.parent,"Boltmail.app")) return false;
#else
    if (!remove_leaf(installation.parent,"Boltmail")) return false;
#endif
    return clean_directory(installation.parent);
}

static bool stage_location(const char *token) {
    if (strlen(token)!=24 || strspn(token,"0123456789abcdef")!=24) return false;
    char name[64];
    snprintf(name,sizeof name,".boltmail-update-%s",token);
    if (!child_path(installation.temporary,installation.parent,name)) return false;
#ifdef _WIN32
    return child_path(installation.staged,installation.temporary,"Boltmail.exe");
#elif defined(__APPLE__)
    return child_path(installation.staged,installation.temporary,"Boltmail.app");
#else
    return child_path(installation.staged,installation.temporary,"Boltmail");
#endif
}

#ifndef _WIN32
static const char *const subfolders[] = {
#ifdef __APPLE__
    "Contents","Contents/MacOS","Contents/Resources","Contents/_CodeSignature","Contents/Helpers","Contents/Frameworks",
#endif
    NULL
};

// Leave unrelated files and linked directories alone. A partial staging
// tree may be removed, but only through this same compiled inventory.
static bool tree_matches(const char *root, const char *folder) {
    UpdatePath path;
    if (*folder && !child_path(path,root,folder)) return false;
    const char *here=*folder ? path : root;
    if (!clean_directory(here)) return false;
    DIR *dir=opendir(here);
    if (!dir) return false;
    int folder_fd=dirfd(dir);
    if (folder_fd<0) { closedir(dir); return false; }
    bool ok=true;
    for (;;) {
        errno=0;
        struct dirent *entry=readdir(dir);
        if (!entry) { ok=errno==0; break; }
        if (!strcmp(entry->d_name,".") || !strcmp(entry->d_name,"..")) continue;
        char relative[256];
        int n=snprintf(relative,sizeof relative,"%s%s%s",folder,*folder?"/":"",entry->d_name);
        if (n<=0 || n>=(int)sizeof relative) { ok=false; break; }
        struct stat st;
        if (fstatat(folder_fd,entry->d_name,&st,AT_SYMLINK_NOFOLLOW)) { ok=false; break; }
        bool known=false;
        if (S_ISDIR(st.st_mode)) {
            for (int i=0; subfolders[i]; ++i) {
                if (!strcmp(relative,subfolders[i])) { known=tree_matches(root,subfolders[i]); break; }
            }
        } else if (S_ISREG(st.st_mode)) {
            for (int i=0; i<MEMBER_COUNT; ++i) if (!strcmp(relative,members[i].path)) { known=true; break; }
        }
        if (!known) { ok=false; break; }
    }
    closedir(dir);
    return ok;
}

static bool swap_packages(void) {
#ifdef __APPLE__
    return renamex_np(installation.staged,installation.current,RENAME_SWAP)==0;
#else
    return renameat2(AT_FDCWD,installation.staged,AT_FDCWD,installation.current,RENAME_EXCHANGE)==0;
#endif
}
#endif

static bool discard_stage(void) {
    if (!clean_directory(installation.temporary)) return false;
#ifdef _WIN32
    DeleteFileW(installation.staged);
    UpdatePath previous;
    if (child_path(previous,installation.temporary,"previous.exe")) DeleteFileW(previous);
    return RemoveDirectoryW(installation.temporary)!=0;
#else
    const char *root=installation.staged;
    if (tree_matches(root,"")) {
        UpdatePath path;
        for (int i=0;i<MEMBER_COUNT;++i) if (child_path(path,root,members[i].path)) unlink(path);
        for (int i=(int)(sizeof subfolders/sizeof *subfolders)-2; i>=0; --i)
            if (child_path(path,root,subfolders[i])) rmdir(path);
        rmdir(root);
    }
    return rmdir(installation.temporary)==0;
#endif
}

static bool create_stage(void) {
    if (!installed_location()) return false;
    uint8_t bytes[32];
    if (!bm_random(bytes,sizeof bytes)) return false;
    for (int i=0; i<12; ++i) snprintf(installation.nonce+i*2,3,"%02x",bytes[i]);
    if (!stage_location(installation.nonce)) return false;
#ifdef _WIN32
    return CreateDirectoryW(installation.temporary,NULL)!=0;
#else
    if (!tree_matches(installation.current,"") || mkdir(installation.temporary,0700)) return false;
    if (mkdir(installation.staged,0755)) { discard_stage(); return false; }
    for (int i=0; subfolders[i]; ++i) {
        UpdatePath path;
        if (!child_path(path,installation.staged,subfolders[i]) || mkdir(path,0755)) {
            discard_stage();
            return false;
        }
    }
    return true;
#endif
}

static FILE *create_member(const Member *entry) {
#ifdef _WIN32
    (void)entry;
    int fd=_wopen(installation.staged,_O_CREAT|_O_EXCL|_O_WRONLY|_O_BINARY|_O_NOINHERIT,_S_IREAD|_S_IWRITE);
    if (fd<0) return NULL;
    FILE *f=_fdopen(fd,"wb");
    if (!f) _close(fd);
#else
    UpdatePath path;
    if (!child_path(path,installation.staged,entry->path)) return NULL;
    int fd=open(path,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,entry->executable ? 0755 : 0644);
    if (fd<0) return NULL;
    FILE *f=fdopen(fd,"wb");
    if (!f) close(fd);
#endif
    return f;
}

static bool verify_installation(const Release *release) {
    (void)release;
#ifdef __APPLE__
    return trusted_mac_release(installation.current,installation.staged,release->tag+(release->tag[0]=='v'));
#elif defined(_WIN32)
    DWORD type=0;
    return GetBinaryTypeW(installation.staged,&type) && type==SCS_64BIT_BINARY;
#else
    UpdatePath binary;
    if (!child_path(binary,installation.staged,members[0].path) || access(binary,X_OK)) return false;
    FILE *file=fopen(binary,"rb");
    if (!file) return false;
    uint8_t header[20];
    bool ok=fread(header,1,sizeof header,file)==sizeof header && !memcmp(header,"\177ELF\002\001",6) &&
            (read16(header+16)==2 || read16(header+16)==3) && read16(header+18)==62;
    fclose(file);
    return ok;
#endif
}

// Remember only the randomly named staging directory. The old application
// stays there until the replacement reaches its running event loop.
typedef struct { char token[24]; uint64_t version; } Previous;
static void cleanup_previous(uint64_t version) {
    Previous record={0};
    char token[25]={0};
    if (bm_read(PREVIOUS_MARK,(uint8_t *)&record,sizeof record)!=(int)sizeof record || record.version>version) return;
    memcpy(token,record.token,24);
    if (!installed_location() || !stage_location(token)) return;
    if (discard_stage()) bm_save(PREVIOUS_MARK,NULL,0);
}

static bool commit_package(uint64_t version) {
    Previous record={.version=version};
    memcpy(record.token,installation.nonce,24);
    if (!clean_directory(installation.temporary) ||
        !bm_save(PREVIOUS_MARK,(Bytes)&record,sizeof record)) return false;
#ifdef _WIN32
    UpdatePath previous;
    if (!child_path(previous,installation.temporary,"previous.exe") ||
        !MoveFileExW(installation.current,previous,MOVEFILE_WRITE_THROUGH)) return false;
    if (!MoveFileExW(installation.staged,installation.current,MOVEFILE_WRITE_THROUGH)) {
        // Never delete the only copy of the running executable.
        if (!MoveFileExW(previous,installation.current,MOVEFILE_WRITE_THROUGH)) {
            bm_save(PREVIOUS_MARK,NULL,0);
            installation.temporary[0]=0;
        }
        return false;
    }
#else
    if (!tree_matches(installation.current,"") || !tree_matches(installation.staged,"") ||
        !swap_packages()) return false;
#endif
    installation.swapped=true;
    return true;
}

static bool launch_package(void) {
#ifdef _WIN32
    STARTUPINFOW start={0};
    PROCESS_INFORMATION process={0};
    start.cb=sizeof start;
    if (!CreateProcessW(installation.program,NULL,NULL,NULL,FALSE,0,NULL,installation.parent,&start,&process)) return false;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
#else
    // exec releases the old image and never returns on success.
    // A shell may have launched from the old installation directory.
    // Do not leave the replacement in a directory it will remove.
    if (chdir(installation.parent)) return false;
    char *args[]={installation.program,NULL};
    execv(installation.program,args);
    return false;
#endif
}

// Run only after draft recovery, local writes and window teardown, or
// before startup for an explicitly deferred install. A failed spawn gets
// a single rollback attempt. Neither path retries the same update at boot.
static bool relaunch_package(void) {
    if (!installation.swapped) return false;
    if (launch_package()) return true;
    bm_save(PREVIOUS_MARK,NULL,0);
    bm_save(PENDING_FILE,NULL,0);
#ifdef _WIN32
    UpdatePath previous;
    if (!child_path(previous,installation.temporary,"previous.exe") ||
        !MoveFileExW(previous,installation.current,MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return false;
#else
    if (!swap_packages()) return false;
#endif
    installation.swapped=false;
    discard_stage();
    return launch_package();
}
