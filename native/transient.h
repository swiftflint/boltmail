// Session-only uploads are encrypted exactly like recoverable ones. They
// have no durable pathname or plaintext fallback, even if the app crashes.
// Only the UI thread manages this list. The network worker receives a
// separate handle for each source before it starts.
#pragma once
#include "attachments.h"
#include <fcntl.h>

typedef struct Temporary {
    struct Temporary *next;
    uint8_t id[BM_PART_ID];
    FILE *stream;
} Temporary;

static Temporary *temporary;

static Temporary **find_temp(Bytes id) {
    Temporary **slot = &temporary;
    while (*slot && memcmp((*slot)->id, id, BM_PART_ID)) slot = &(*slot)->next;
    return slot;
}

static FILE *scratch_file(Bytes id) {
    if (*find_temp(id)) return NULL;
#ifdef _WIN32
    wchar_t path[32768];
    DWORD len = GetTempPathW(32768, path);
    if (!len || len >= 32768 - 64) return NULL;
    if (swprintf(path + len, 64, L"boltmail-%.*hs.tmp", BM_PART_ID, (const char *)id) < 0) return NULL;
    HANDLE h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_NEW,
                           FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    int fd = _open_osfhandle((intptr_t)h, _O_RDWR | _O_BINARY | _O_NOINHERIT);
    if (fd < 0) { CloseHandle(h); return NULL; }
    FILE *stream = _fdopen(fd, "w+b");
    if (!stream) _close(fd);
    return stream;
#else
    FILE *stream = tmpfile();
    if (stream && fcntl(fileno(stream), F_SETFD, FD_CLOEXEC) < 0) {
        fclose(stream);
        return NULL;
    }
    return stream;
#endif
}

static bool remember_temp(Bytes id, FILE *file) {
    Temporary *entry = malloc(sizeof *entry);
    if (!entry) return false;
    memcpy(entry->id, id, BM_PART_ID);
    entry->next = temporary;
    entry->stream = file;
    temporary = entry;
    return true;
}

static FILE *attachment_reader(Bytes id) {
    Temporary *entry = *find_temp(id);
    if (!entry) return bm_attachment_open(id, false);
#ifdef _WIN32
    int fd = _dup(_fileno(entry->stream));
    if (fd < 0) return NULL;
    SetHandleInformation((HANDLE)_get_osfhandle(fd), HANDLE_FLAG_INHERIT, 0);
    FILE *copy = _fdopen(fd, "rb");
    if (!copy) _close(fd);
#else
    int fd = fcntl(fileno(entry->stream), F_DUPFD_CLOEXEC, 3);
    if (fd < 0) return NULL;
    FILE *copy = fdopen(fd, "rb");
    if (!copy) close(fd);
#endif
    if (copy && fseek(copy, 0, SEEK_SET)) { fclose(copy); return NULL; }
    return copy;
}

int32_t bm_retire_file(SLICE(id)) {
    if (!bm_part_id(id, id_len)) return 0;
    Temporary **slot = find_temp(id);
    Temporary *entry = *slot;
    if (!entry) return bm_attachment_remove(id, id_len);
    *slot = entry->next;
    int result = fclose(entry->stream);
    free(entry);
    return result == 0;
}

// A reconnect can unlock Secret Service while the user is still editing
// a draft. Publish its encrypted files before allowing disk recovery.
int32_t bm_keep_files(void) {
    while (temporary) {
        Bytes id = temporary->id;
        FILE *input = attachment_reader(id);
        if (!input) return 0;
        FILE *dest = bm_attachment_open(id, true);
        if (!dest) { fclose(input); return 0; }
        uint8_t data[8192];
        bool ok = true;
        size_t n;
        while ((n = fread(data, 1, sizeof data, input))) {
            if (fwrite(data, 1, n, dest) != n) { ok = false; break; }
        }
        ok = ok && feof(input) && !ferror(input) && !fflush(dest);
#ifdef _WIN32
        if (ok) ok = !_commit(_fileno(dest));
#else
        if (ok) ok = !fsync(fileno(dest));
#endif
        fclose(input);
        ok = !fclose(dest) && ok;
        if (!ok) { bm_attachment_remove(id, BM_PART_ID); return 0; }
        if (!bm_retire_file(id, BM_PART_ID)) return 0;
    }
    return 1;
}
