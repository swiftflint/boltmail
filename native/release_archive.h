#pragma once
#include "release_protocol.h"

// Accept only the files produced by tools/release.mjs. The installer uses
// these compiled names for every path. No directory, path, mode or link
// supplied by a ZIP file is ever passed to the filesystem.
typedef struct { const char *path; bool executable, optional; } Member;

#if defined(_WIN32)
#define BM_ARCHIVE_ROOT ""
static const Member members[] = {{"Boltmail.exe",true,false}};
#elif defined(__APPLE__)
#define BM_ARCHIVE_ROOT "Boltmail.app/"
static const Member members[] = {
    {"Contents/MacOS/boltmail",true,false}, {"Contents/Info.plist",false,false},
    {"Contents/Resources/Boltmail.icns",false,false}, {"Contents/Resources/arrival.wav",false,false},
    {"Contents/Resources/reminder.wav",false,false}, {"Contents/_CodeSignature/CodeResources",false,false},
    {"Contents/Helpers/BoltmailIntelligence",true,true}, {"Contents/Frameworks/libsodium.dylib",true,true},
    {"Contents/Resources/libsodium-LICENSE",false,true}, {"Contents/CodeResources",false,false}
};
#else
#define BM_ARCHIVE_ROOT "Boltmail/"
static const Member members[] = {
    {"boltmail",true,false}, {"boltmail.desktop",false,false}, {"boltmail.png",false,false},
    {"BoltmailSans-OFL.txt",false,false}, {"GeistMono-OFL.txt",false,false},
    {"FreeType-LICENSE",false,false}, {"curl-LICENSE",false,false}
};
#endif

enum { MEMBER_COUNT = sizeof members/sizeof *members };
typedef enum { UNPACK_OK, UNPACK_INVALID, UNPACK_IO } UnpackResult;
typedef struct { FILE *file; ReleaseHash hash; size_t left; } Archive;
typedef struct { uint32_t offset, size, crc; bool verified; } IndexEntry;

static uint16_t read16(Bytes p) { return (uint16_t)(p[0] | p[1]<<8); }
static uint32_t read32(Bytes p) { return read16(p) | (uint32_t)read16(p+2)<<16; }

static bool take_bytes(Archive *a, uint8_t *dst, size_t count) {
    if (count > a->left || fread(dst,1,count,a->file)!=count || !hash_add(&a->hash,dst,count)) return false;
    a->left-=count;
    return true;
}

static int read_name(Archive *a, unsigned count) {
    uint8_t buf[160];
    size_t base=sizeof BM_ARCHIVE_ROOT - 1;
    if (count <= base || count >= sizeof buf || !take_bytes(a,buf,count) ||
        memcmp(buf,BM_ARCHIVE_ROOT,base)) return -1;
    for (int i=0; i<MEMBER_COUNT; ++i)
        if (count==base+strlen(members[i].path) && !memcmp(buf+base,members[i].path,count-base)) return i;
    return -1;
}

// The signed archive is an ordinary, flat set of ZIP_STORED records. No
// decompressor, unbounded allocations, ZIP64 or data descriptors are needed.
static UnpackResult unpack_members(Archive *a, size_t length, FILE *(*create)(const Member *)) {
    uint8_t header[46];
    IndexEntry seen[MEMBER_COUNT]={0};
    unsigned files=0, bytes=0;
    for (;;) {
        unsigned offset=(unsigned)(length-a->left);
        if (!take_bytes(a,header,4)) return UNPACK_INVALID;
        if (read32(header)==0x02014b50) break;
        if (read32(header)!=0x04034b50 || files>=MEMBER_COUNT || !take_bytes(a,header+4,26) ||
            read16(header+6) || read16(header+8) || read16(header+28)) return UNPACK_INVALID;
        int i=read_name(a,read16(header+26));
        unsigned size=read32(header+22);
        if (i<0 || seen[i].size || !size || size>BM_APP_MAX-bytes || size!=read32(header+18) || size>a->left)
            return UNPACK_INVALID;
        seen[i]=(IndexEntry){offset,size,read32(header+14),false};
        bytes+=size;
        ++files;
        FILE *out=create ? create(&members[i]) : NULL;
        if (create && !out) return UNPACK_IO;
        UnpackResult result=UNPACK_OK;
        while (size) {
            uint8_t block[16384];
            unsigned n=size < sizeof block ? size : sizeof block;
            if (!take_bytes(a,block,n)) { result=UNPACK_INVALID; break; }
            if (out && fwrite(block,1,n,out)!=n) { result=UNPACK_IO; break; }
            size-=n;
        }
        if (out) {
            if (fflush(out)) result=UNPACK_IO;
#ifdef _WIN32
            if (_commit(_fileno(out))) result=UNPACK_IO;
#else
            if (fsync(fileno(out))) result=UNPACK_IO;
#endif
            if (fclose(out)) result=UNPACK_IO;
        }
        if (result!=UNPACK_OK) return result;
    }
    const size_t index=length-a->left-4;
    for (unsigned n=0; n<files; ++n) {
        if ((n && !take_bytes(a,header,4)) || read32(header)!=0x02014b50 ||
            !take_bytes(a,header+4,42) || read16(header+8) || read16(header+10) ||
            read16(header+30) || read16(header+32) || read16(header+34) ||
            (read16(header+40)&0170000)!=0100000) return UNPACK_INVALID;
        int i=read_name(a,read16(header+28));
        if (i<0 || seen[i].verified || !seen[i].size || seen[i].offset!=read32(header+42) ||
            seen[i].crc!=read32(header+16) || seen[i].size!=read32(header+20) ||
            seen[i].size!=read32(header+24)) return UNPACK_INVALID;
        seen[i].verified=true;
    }
    for (int i=0; i<MEMBER_COUNT; ++i)
        if (!seen[i].verified && !members[i].optional) return UNPACK_INVALID;
    const size_t index_size=length-a->left-index;
    if (!take_bytes(a,header,22) || read32(header)!=0x06054b50 || read32(header+4) ||
        read16(header+8)!=files || read16(header+10)!=files || read32(header+12)!=index_size ||
        read32(header+16)!=index || read16(header+20) || a->left) return UNPACK_INVALID;
    return UNPACK_OK;
}

static UnpackResult read_archive(FILE *file, const Release *release, FILE *(*create)(const Member *)) {
    Archive a={.file=file,.left=release->size};
    uint8_t digest[32];
    UnpackResult result=UNPACK_INVALID;
    if (hash_start(&a.hash)) {
        result=unpack_members(&a,release->size,create);
        if (result==UNPACK_OK && (fgetc(file)!=EOF || ferror(file) || !hash_result(&a.hash,digest) ||
                                memcmp(digest,release->digest,32))) result=UNPACK_INVALID;
    }
    hash_close(&a.hash);
    return result;
}
