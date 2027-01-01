// File contents stay out of draft recovery, the outbox and the request queue.
// A 57-byte group produces exactly one 76-character MIME line. Whole chunks
// therefore never need padding except at the very end of an attachment.
#include "attachments.h"
#include "network.h"
#ifdef _WIN32
#include <io.h>
#include <wincrypt.h>
#include <dpapi.h>
#else
#include <unistd.h>
#include <sodium.h>
#endif
#include "transient.h"

enum { LINES = 128, CHUNK = 57 * LINES, ENCODED = 78 * LINES };
typedef struct {
    FILE *file;
    Bytes id;
    size_t remaining, size;
#ifndef _WIN32
    crypto_secretstream_xchacha20poly1305_state stream;
#endif
} Part;

#ifdef _WIN32
// Bind DPAPI records to their position, the random local file ID, the total
// byte count and this mailbox. Use a fresh OS-protected record per chunk.
static bool part_begin(Part *p, const uint8_t key[32], bool write) {
    (void)key; (void)write;
    return p->file != NULL;
}

static bool part_io(Part *p, const uint8_t key[32], uint8_t *plain, size_t n, bool write) {
    uint8_t context[32 + BM_PART_ID + 16];
    uint64_t position[] = {p->size, p->remaining};
    memcpy(context, key, 32);
    memcpy(context + 32, p->id, BM_PART_ID);
    memcpy(context + 32 + BM_PART_ID, position, sizeof position);
    DATA_BLOB entropy = {sizeof context, context}, result = {0};
    bool ok = false;
    if (write) {
        DATA_BLOB input = {(DWORD)n, plain};
        if (CryptProtectData(&input, L"Boltmail attachment", &entropy, NULL, NULL,
                             CRYPTPROTECT_UI_FORBIDDEN, &result)) {
            ok = fwrite(&result.cbData, sizeof(DWORD), 1, p->file) == 1 &&
                 fwrite(result.pbData, 1, result.cbData, p->file) == result.cbData;
        }
    } else {
        uint8_t bytes[CHUNK + 4096];
        DATA_BLOB input = {0, bytes};
        if (fread(&input.cbData, sizeof(DWORD), 1, p->file) == 1 && input.cbData <= sizeof bytes &&
            fread(bytes, 1, input.cbData, p->file) == input.cbData &&
            CryptUnprotectData(&input, NULL, &entropy, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &result)) {
            ok = result.cbData == n;
            if (ok) memcpy(plain, result.pbData, n);
            wipe((char *)result.pbData, result.cbData);
        }
    }
    wipe((char *)context, sizeof context);
    if (result.pbData) LocalFree(result.pbData);
    return ok;
}
#else
static bool part_begin(Part *p, const uint8_t key[32], bool write) {
    uint8_t subkey[crypto_secretstream_xchacha20poly1305_KEYBYTES];
    uint8_t header[crypto_secretstream_xchacha20poly1305_HEADERBYTES];
    if (crypto_kdf_derive_from_key(subkey, sizeof subkey, 1, "BMSTAGE1", key)) return false;
    bool ok;
    if (write) {
        ok = crypto_secretstream_xchacha20poly1305_init_push(&p->stream, header, subkey) == 0 &&
             fwrite(header, 1, sizeof header, p->file) == sizeof header;
    } else {
        ok = fread(header, 1, sizeof header, p->file) == sizeof header &&
             crypto_secretstream_xchacha20poly1305_init_pull(&p->stream, header, subkey) == 0;
    }
    sodium_memzero(subkey, sizeof subkey);
    return ok;
}

static bool part_io(Part *p, const uint8_t key[32], uint8_t *plain, size_t n, bool write) {
    (void)key;
    uint8_t sealed[CHUNK + crypto_secretstream_xchacha20poly1305_ABYTES];
    const size_t size = n + crypto_secretstream_xchacha20poly1305_ABYTES;
    unsigned char tag = p->remaining == n ? crypto_secretstream_xchacha20poly1305_TAG_FINAL :
                                           crypto_secretstream_xchacha20poly1305_TAG_MESSAGE;
    if (write) {
        return crypto_secretstream_xchacha20poly1305_push(&p->stream, sealed, NULL,
                    plain, n, p->id, BM_PART_ID, tag) == 0 &&
               fwrite(sealed, 1, size, p->file) == size;
    }
    unsigned char actual;
    unsigned long long bytes;
    return fread(sealed, 1, size, p->file) == size &&
           crypto_secretstream_xchacha20poly1305_pull(&p->stream, plain, &bytes, &actual,
                    sealed, size, p->id, BM_PART_ID) == 0 && bytes == n && actual == tag;
}
#endif

static int64_t stage(SLICE(path), SLICE(id), bool ephemeral, SLICE(data)) {
    if (!bm_part_id(id, id_len)) return -1;
    size_t length = data_len;
    FILE *src = data ? NULL : bm_chosen_file(path, path_len, &length);
    if (!data && !src) return -1;
    uint8_t key[32] = {0}, bytes[CHUNK];
    Part p = {.id = id, .size = length, .remaining = length};
    bool ok = length > 0 && length <= BM_FILE_LIMIT && bm_part_key(key);
    if (ok) {
        p.file = ephemeral ? scratch_file(id) : bm_attachment_open(id, true);
        ok = p.file && part_begin(&p, key, true);
    }
    while (ok && p.remaining) {
        size_t n = p.remaining < CHUNK ? p.remaining : CHUNK;
        if (data) memcpy(bytes, data + length - p.remaining, n);
        else ok = fread(bytes, 1, n, src) == n;
        ok = ok && part_io(&p, key, bytes, n, true);
        p.remaining -= n;
    }
    if (src) {
        ok = ok && fgetc(src) == EOF && !ferror(src);
        fclose(src);
    }
    if (p.file) {
        ok = ok && !fflush(p.file);
#ifdef _WIN32
        if (ok && !ephemeral) ok = !_commit(_fileno(p.file));
#else
        if (ok && !ephemeral) ok = !fsync(fileno(p.file));
#endif
        if (ephemeral) {
            ok = ok && remember_temp(id, p.file);
            if (!ok) fclose(p.file);
        } else {
            ok = !fclose(p.file) && ok;
            if (!ok) bm_attachment_remove(id, id_len);
        }
    }
    wipe((char *)bytes, sizeof bytes);
    wipe((char *)key, sizeof key);
    wipe((char *)&p, sizeof p);
    return ok ? (int64_t)length : (length ? -1 : 0);
}

int64_t bm_stage_file(SLICE(path), SLICE(id)) {
    return stage(path, path_len, id, id_len, false, NULL, 0);
}

int64_t bm_stage_temporary(SLICE(path), SLICE(id)) {
    return stage(path, path_len, id, id_len, true, NULL, 0);
}

int64_t bm_stage_bytes(SLICE(data), SLICE(id), int32_t ephemeral) {
    if (!data || !data_len) return -1;
    return stage(NULL, 0, id, id_len, ephemeral != 0, data, data_len);
}

struct Upload {
    uint8_t key[32];
    Part file;
    FILE *sources[8];
    size_t index;
    size_t offset, at, ready;
    uint8_t lines[ENCODED];
};

// The internal marker is NUL, a fixed-size random ID, a colon, size in
// decimal, then NUL. The public MIME builder only emits ASCII and CRLF.
static bool marker(const struct Job *j, size_t *at, Part *p) {
    const uint8_t *src = (const uint8_t *)j->body;
    size_t i = *at;
    if (j->body_len - i < BM_PART_ID + 4 || src[i++] != 0 ||
        !bm_part_id(src + i, BM_PART_ID)) return false;
    p->id = src + i;
    i += BM_PART_ID;
    if (src[i++] != ':') return false;
    size_t n = 0;
    while (i < j->body_len && src[i] >= '0' && src[i] <= '9') {
        n = n * 10 + src[i++] - '0';
        if (n > BM_FILE_LIMIT) return false;
    }
    if (!n || i >= j->body_len || src[i++] != 0) return false;
    p->remaining = p->size = n;
    *at = i;
    return true;
}

bool bm_prepare_upload(struct Job *j) {
    size_t i = 0, files = 0, bytes = 0;
    Bytes ids[8];
    j->wire_len = j->body_len;
    while (i < j->body_len) {
        const char *found = memchr(j->body + i, 0, j->body_len - i);
        if (!found) break;
        size_t start = (size_t)(found - j->body);
        i = start;
        Part p = {0};
        if (++files > 8 || !marker(j, &i, &p)) return false;
        ids[files - 1] = p.id;
        bytes += p.size;
        if (bytes > BM_FILE_LIMIT) return false;
        j->wire_len -= i - start;
        j->wire_len += (p.size + 2) / 3 * 4 + (p.size + 56) / 57 * 2;
    }
    if (!files || j->wire_len > BM_UPLOAD_LIMIT ||
        (j->kind == STAGED_PREVIEW && (files != 1 || bytes > BM_PREVIEW_LIMIT))) return false;
    j->upload = calloc(1, sizeof *j->upload);
    if (!j->upload || !bm_part_key(j->upload->key)) return false;
    for (size_t k = 0; k < files; ++k) {
        j->upload->sources[k] = attachment_reader(ids[k]);
        if (!j->upload->sources[k]) return false;
    }
    return true;
}

static size_t encode_lines(uint8_t *out, const uint8_t *src, size_t len) {
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t i = 0, w = 0;
    while (i < len) {
        size_t end = len - i < 57 ? len : i + 57;
        while (end - i >= 3) {
            unsigned a = src[i], b = src[i+1], c = src[i+2];
            out[w++] = digits[a >> 2];
            out[w++] = digits[(a & 3) << 4 | b >> 4];
            out[w++] = digits[(b & 15) << 2 | c >> 6];
            out[w++] = digits[c & 63];
            i += 3;
        }
        if (i < end) {
            unsigned a = src[i], b = i + 1 < end ? src[i+1] : 0;
            out[w++] = digits[a >> 2];
            out[w++] = digits[(a & 3) << 4 | b >> 4];
            out[w++] = i + 1 < end ? digits[(b & 15) << 2] : '=';
            out[w++] = '=';
            i = end;
        }
        out[w++] = '\r';
        out[w++] = '\n';
    }
    return w;
}

static bool refill(struct Upload *u) {
    Part *p = &u->file;
    size_t n = p->remaining < CHUNK ? p->remaining : CHUNK;
    uint8_t bytes[CHUNK];
    bool ok = n && part_io(p, u->key, bytes, n, false);
    if (ok) {
        u->at = 0;
        u->ready = encode_lines(u->lines, bytes, n);
        p->remaining -= n;
        if (!p->remaining) {
            ok = fgetc(p->file) == EOF && !ferror(p->file);
            fclose(p->file);
            p->file = NULL;
        }
    }
    wipe((char *)bytes, sizeof bytes);
    return ok;
}

size_t bm_upload_read(struct Job *j, uint8_t *dst, size_t capacity) {
    struct Upload *u = j->upload;
    if (!u) return SIZE_MAX;
    size_t written = 0;
    while (written < capacity) {
        if (atomic_load(&j->cancelled)) return SIZE_MAX;
        size_t n = capacity - written;
        if (u->at != u->ready) {
            if (n > u->ready - u->at) n = u->ready - u->at;
            memcpy(dst + written, u->lines + u->at, n);
            u->at += n;
        } else if (u->file.file) {
            if (!refill(u)) return SIZE_MAX;
            continue;
        } else if (u->offset == j->body_len) break;
        else if (!j->body[u->offset]) {
            if (!marker(j, &u->offset, &u->file)) return SIZE_MAX;
            if (u->index >= 8) return SIZE_MAX;
            u->file.file = u->sources[u->index];
            u->sources[u->index++] = NULL;
            if (!u->file.file || !part_begin(&u->file, u->key, false)) return SIZE_MAX;
            continue;
        } else {
            if (n > j->body_len - u->offset) n = j->body_len - u->offset;
            const char *src = j->body + u->offset;
            const char *end = memchr(src, 0, n);
            if (end) n = (size_t)(end - src);
            memcpy(dst + written, src, n);
            u->offset += n;
        }
        written += n;
    }
    return written;
}

void bm_finish_upload(struct Job *j) {
    if (!j->upload) return;
    if (j->upload->file.file) fclose(j->upload->file.file);
    for (size_t k = 0; k < 8; ++k)
        if (j->upload->sources[k]) fclose(j->upload->sources[k]);
    wipe((char *)j->upload, sizeof *j->upload);
    free(j->upload);
    j->upload = NULL;
}

// Use the same authenticated chunks and private handle as the upload worker.
// No preview may name a filesystem path or expose partially verified content.
uint8_t *bm_read_staged(struct Job *j, size_t *length) {
    Part p = {0};
    size_t pos = 0;
    struct Upload *u = j->upload;
    if (!u || !marker(j, &pos, &p) || p.size > BM_PREVIEW_LIMIT || pos != j->body_len || !u->sources[0]) return NULL;
    p.file = u->sources[0];
    uint8_t *raw = malloc(p.size);
    bool ok = raw && part_begin(&p, u->key, false);
    while (ok && p.remaining) {
        size_t n = p.remaining < CHUNK ? p.remaining : CHUNK;
        ok = !atomic_load(&j->cancelled) && part_io(&p, u->key, raw + p.size - p.remaining, n, false);
        p.remaining -= n;
    }
    if (!ok || fgetc(p.file) != EOF || ferror(p.file)) {
        if (raw) { wipe((char *)raw, p.size); free(raw); }
        raw = NULL;
    }
    *length = raw ? p.size : 0;
    wipe((char *)&p, sizeof p);
    return raw;
}
