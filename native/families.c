// Load names, never a face for every installed font. The renderer owns the
// three active families. Only the UI thread changes those or measures text.
#include "fonts.h"
#include "network.h"
#include <stdatomic.h>
#ifdef _WIN32
#define compare_names _stricmp
#else
#include <pthread.h>
#include <strings.h>
#define compare_names strcasecmp
#endif

uint8_t bm_font_roles[BM_ROLES] = {BM_DEFAULT, BM_DEFAULT, BM_DEFAULT};

static bool valid_name(const char *s, size_t n) {
    if (!n || n > 1024) return false;
    for (size_t i = 0; i < n; ++i) if ((unsigned char)s[i] < 32 || s[i] == 127) return false;
    return true;
}

int32_t bm_use_font(int32_t role, SLICE(family)) {
    if ((unsigned)role >= BM_ROLES) return 0;
    char name[1025] = {0};
    bool valid = !family_len || valid_name((const char *)family, family_len);
    if (valid && family_len) memcpy(name, family, family_len);
    int choice = !*name || !compare_names(name, BM_DEFAULT_NAME) ? BM_DEFAULT :
#ifdef _WIN32
        // Uses the separate text and heading cuts of Windows 11.
        !compare_names(name, "Segoe UI") ? BM_SYSTEM :
#endif
        !compare_names(name, "Geist Mono") ? BM_GEIST : BM_INSTALLED;
    if (!bm_set_family(role, choice == BM_INSTALLED ? name : NULL)) {
        valid = false;
        choice = BM_DEFAULT;
    }
    bm_font_roles[role] = (uint8_t)choice;
    return valid;
}

// The worker owns these buffers until it publishes READY. The caller takes
// one newline-separated snapshot and releases the temporary names immediately.
enum { EMPTY, LOADING, READY };
static atomic_int state;
static char **names;
static size_t count, capacity, bytes;

static void collect(const char *name) {
    if (!name || !valid_name(name, strlen(name)) ||
        !compare_names(name, BM_DEFAULT_NAME) || !compare_names(name, "Geist Mono")) return;
    if (capacity == count) {
        size_t next = capacity ? capacity * 2 : 128;
        char **more = realloc(names, next * sizeof(*names));
        if (!more) return;
        capacity = next;
        names = more;
    }
    char *item = copy_bytes((Bytes)name, strlen(name));
    if (item) names[count++] = item;
}

static int order(const void *left, const void *right) {
    return compare_names(*(char *const *)left, *(char *const *)right);
}

#ifdef _WIN32
static DWORD WINAPI discover(void *unused) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#else
static void *discover(void *unused) {
#endif
    (void)unused;
    bm_installed_families(collect);
    if (count > 1) qsort(names, count, sizeof(*names), order);
    size_t kept = 0;
    for (size_t i = 0; i < count; ++i) {
        char *name = names[i];
        if (kept && !compare_names(names[kept - 1], name)) { free(name); continue; }
        names[kept++] = name;
        bytes += strlen(name) + 1;
    }
    count = kept;
    atomic_store(&state, READY);
    bm_signal_window();
    return 0;
}

int64_t bm_font_families(BUFFER(out)) {
    int status = atomic_load(&state);
    if (status == LOADING) return -1;
    if (status == EMPTY) {
        atomic_store(&state, LOADING);
#ifdef _WIN32
        HANDLE thread = CreateThread(NULL, 0, discover, NULL, 0, NULL);
        if (thread) { CloseHandle(thread); return -1; }
#else
        pthread_t thread;
        if (!pthread_create(&thread, NULL, discover, NULL)) { pthread_detach(thread); return -1; }
#endif
        atomic_store(&state, EMPTY);
        return 0;
    }
    if (out_len < bytes) return (int64_t)bytes;
    size_t used = 0;
    for (size_t i = 0; i < count; ++i) {
        size_t len = strlen(names[i]);
        memcpy(out + used, names[i], len);
        out[used + len] = '\n';
        used += len + 1;
        free(names[i]);
    }
    free(names);
    names = NULL;
    count = capacity = bytes = 0;
    atomic_store(&state, EMPTY);
    return (int64_t)used;
}
