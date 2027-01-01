#pragma once
#include "release_crypto.h"

typedef struct {
    uint8_t packet[BM_CHANNEL];
    char tag[24];
    uint64_t version;
    size_t size;
    uint8_t digest[32];
} Release;

static uint64_t release_version(const char *text) {
    uint64_t value=0;
    for (int i=0; i<3; ++i) {
        const char *start=text;
        unsigned n=0;
        while (*text>='0' && *text<='9') {
            if (text-start>=6 || (text!=start && *start=='0')) return UINT64_MAX;
            n=n*10u+(unsigned)(*text++-'0');
        }
        if (text==start || *text!=(i<2 ? '.' : '\0')) return UINT64_MAX;
        value=value*1000000u+n;
        ++text;
    }
    return value;
}

static int hex_nibble(char c) {
    if (c>='0' && c<='9') return c-'0';
    if (c>='a' && c<='f') return 10+c-'a';
    return -1;
}

// Signature covers all four fields including the zero padding. Validate
// the signed target and numeric tag before building any download URL.
static bool release_parse(Release *release) {
    if (!verify_channel(release->packet)) return false;
    char text[BM_DESCRIPTOR];
    memcpy(text,release->packet,sizeof text);
    if (memcmp(text,"BM1\n",4) || text[sizeof text-1]) return false;
    char *tag=text+4, *target=strchr(tag,'\n');
    if (!target || target-tag >= (int)sizeof release->tag) return false;
    *target++=0;
    uint64_t version=release_version(tag+(*tag=='v'));
    if (version==UINT64_MAX) return false;
    char *size=strchr(target,'\n');
    if (!size) return false;
    *size++=0;
    if (strcmp(target,BM_RELEASE_TARGET)) return false;
    size_t length=0;
    if (*size=='0') return false;
    while (*size>='0' && *size<='9') {
        length=length*10+(*size++-'0');
        if (length>BM_ARCHIVE_MAX) return false;
    }
    if (!length || *size!='\n' || strlen(++size)!=65 || size[64]!='\n') return false;
    for (char *p=size+65; p<text+sizeof text; ++p) if (*p) return false;
    for (unsigned i=0; i<32; ++i) {
        int a=hex_nibble(size[i*2]), b=hex_nibble(size[i*2+1]);
        if (a<0 || b<0) return false;
        release->digest[i]=(uint8_t)(a*16+b);
    }
    strcpy(release->tag,tag);
    release->version=version;
    release->size=length;
    return true;
}
