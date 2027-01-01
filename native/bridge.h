#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>

typedef const uint8_t *Bytes;
#define SLICE(a) Bytes a, size_t a##_len
#define BUFFER(a) uint8_t *a, size_t a##_len

static inline char *copy_bytes(Bytes data, size_t len) {
    if (len > 64u * 1024u * 1024u || (len && !data)) return NULL;
    char *s = malloc(len + 1);
    if (!s) return NULL;
    if (len) memcpy(s, data, len);
    s[len] = 0;
    return s;
}

static inline size_t copy_out(BUFFER(out), const void *value, size_t n) {
    if (!value || n > out_len) return 0;
    if (n) memcpy(out, value, n);
    return n;
}

static inline void wipe(char *p, size_t n) {
    volatile unsigned char *q = (volatile unsigned char *)p;
    while (n--) *q++ = 0;
}

#ifdef _WIN32
#include <winsock2.h>
#include <windows.h>
static inline wchar_t *wide(const char *s, int n) {
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, n, NULL, 0);
    if (!count) return NULL;
    wchar_t *w = calloc((size_t)count + 1, sizeof(*w));
    if (w) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, n, w, count);
    return w;
}
#endif
