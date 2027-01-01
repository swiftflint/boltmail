#pragma once
#include "bridge.h"
#include <stdatomic.h>

// Updates stay off until Boltmail publishes its own signed releases. The
// reserved .invalid domain never resolves, so the upstream app cannot be
// installed over this one. Replace the signing key along with this address.
#define BM_RELEASE_ROOT "https://updates.boltmail.invalid/releases/"
#if defined(__APPLE__) && (defined(__aarch64__) || defined(__arm64__))
#define BM_RELEASE_TARGET "macos-arm64"
#elif defined(_WIN32) && defined(_WIN64) && (defined(_M_X64) || defined(__x86_64__))
#define BM_RELEASE_TARGET "windows-x86_64"
#elif defined(__linux__) && defined(__x86_64__)
#define BM_RELEASE_TARGET "linux-x86_64"
#else
#define BM_RELEASE_TARGET "unsupported"
#endif
#define BM_RELEASE_FILE "Boltmail-" BM_RELEASE_TARGET
#define BM_RELEASE_CHECK BM_RELEASE_ROOT "latest/download/" BM_RELEASE_FILE ".update"

enum {
    BM_DESCRIPTOR = 128, BM_SIGNATURE = 384, BM_CHANNEL = BM_DESCRIPTOR + BM_SIGNATURE,
    BM_APP_MAX = 10000000, BM_ARCHIVE_MAX = BM_APP_MAX + 16384
};

typedef bool (*BMReceive)(void *context, Bytes bytes, size_t count);
// Only the updater's fixed repository and GitHub's HTTPS release asset
// redirects are allowed. Mail credentials never enter this interface.
int bm_release_get(const char *url, atomic_bool *stop, BMReceive receive, void *context);

static inline bool bm_release_url(const char *url) {
    if (!url || strlen(url) >= 8192) return false;
    for (const unsigned char *p = (const unsigned char *)url; *p; ++p)
        if (*p <= 32 || *p >= 127 || *p == '\\' || *p == '#') return false;
    const char *allowed[] = { BM_RELEASE_ROOT, "https://release-assets.githubusercontent.com/",
                             "https://objects.githubusercontent.com/", "https://github-releases.githubusercontent.com/" };
    for (unsigned i=0; i<sizeof allowed/sizeof *allowed; ++i)
        if (!strncmp(url,allowed[i],strlen(allowed[i]))) return true;
    return false;
}
