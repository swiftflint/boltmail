#pragma once
#include "bridge.h"

// Convert a civil minute in a sender's time zone to UTC without changing TZ.
// The desktop, HTTPS workers and keyring helper all share the process timezone.
#define BM_UNKNOWN_ZONE INT64_MIN

#ifdef _WIN32
static int64_t bm_zone_utc(const char *name, int64_t wall) {
    wchar_t input[128], key[128];
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, name, -1, input, 128);
    if (!n) return BM_UNKNOWN_ZONE;
    if (strchr(name, '/')) {
        HMODULE icu = LoadLibraryExW(L"icu.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!icu) return BM_UNKNOWN_ZONE;
        typedef int32_t (*Convert)(const wchar_t *, int32_t, wchar_t *, int32_t, int32_t *);
        Convert convert = (Convert)(uintptr_t)GetProcAddress(icu, "ucal_getWindowsTimeZoneID");
        int32_t error = 0;
        int len = convert ? convert(input, n - 1, key, 127, &error) : 0;
        FreeLibrary(icu);
        if (error > 0 || len <= 0 || len >= 127) return BM_UNKNOWN_ZONE;
        key[len] = 0;
    } else memcpy(key, input, n * sizeof(wchar_t));
    DYNAMIC_TIME_ZONE_INFORMATION info;
    for (DWORD i = 0; EnumDynamicTimeZoneInformation(i, &info) == ERROR_SUCCESS; ++i) {
        if (_wcsicmp(info.TimeZoneKeyName, key)) continue;
        ULARGE_INTEGER value;
        value.QuadPart = (wall * 60 + 11644473600LL) * 10000000LL;
        FILETIME ft = { value.LowPart, value.HighPart };
        SYSTEMTIME from, utc;
        if (!FileTimeToSystemTime(&ft, &from) ||
            !TzSpecificLocalTimeToSystemTimeEx(&info, &from, &utc) ||
            !SystemTimeToFileTime(&utc, &ft)) return BM_UNKNOWN_ZONE;
        value.LowPart = ft.dwLowDateTime;
        value.HighPart = ft.dwHighDateTime;
        return ((int64_t)(value.QuadPart / 10000000) - 11644473600LL) / 60;
    }
    return BM_UNKNOWN_ZONE;
}
#else
static uint32_t tz_be(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static size_t tz_section(const uint8_t *p, size_t n, unsigned width) {
    if (n < 44 || memcmp(p, "TZif", 4)) return 0;
    uint64_t count = tz_be(p + 32), types = tz_be(p + 36);
    uint64_t size = 44 + count * (width + 1) + types * 6 + tz_be(p + 40) +
        (uint64_t)tz_be(p + 28) * (width + 4) + tz_be(p + 24) + tz_be(p + 20);
    if (!types || types > 256 || size > n) return 0;
    return (size_t)size;
}

// RFC 9636. Read only the bounded transition table from the OS tzdata.
// RFC 5545 uses the earlier offset at a fold or a gap.
static int64_t tz_resolve(const uint8_t *p, size_t n, int64_t wall) {
    size_t size = tz_section(p, n, 4);
    if (!size) return BM_UNKNOWN_ZONE;
    unsigned width = 4;
    if (p[4] >= '2' && p[4] <= '4') {
        p += size;
        n -= size;
        size = tz_section(p, n, 8);
        if (!size) return BM_UNKNOWN_ZONE;
        width = 8;
    }
    uint32_t count = tz_be(p + 32), types = tz_be(p + 36);
    const uint8_t *at = p + 44, *index = at + count * width, *offsets = index + count;
    int32_t offset = (int32_t)tz_be(offsets);
    int64_t after = INT64_MIN;
    for (uint32_t i = 0; i < count; ++i, at += width) {
        if (index[i] >= types) return BM_UNKNOWN_ZONE;
        int64_t change = width == 4 ? (int32_t)tz_be(at) :
            (int64_t)(((uint64_t)tz_be(at) << 32) | tz_be(at + 4));
        int32_t next = (int32_t)tz_be(offsets + index[i] * 6u);
        int32_t greater = offset > next ? offset : next;
        if (wall * 60 - greater < change) break;
        after = change;
        offset = next;
    }
    // A rules-only future requires a full POSIX TZ evaluator. Never guess.
    if (width == 8 && at == index && n > size && memchr(p + size, ',', n - size) &&
        (after == INT64_MIN || wall * 60 - offset > after)) return BM_UNKNOWN_ZONE;
    if (offset > 86400 || offset < -86400) return BM_UNKNOWN_ZONE;
    return (wall * 60 - offset) / 60;
}

static int64_t bm_zone_utc(const char *name, int64_t wall) {
    char path[192];
    if (snprintf(path, sizeof(path), "/usr/share/zoneinfo/%s", name) >= (int)sizeof(path)) return BM_UNKNOWN_ZONE;
    FILE *f = fopen(path, "rb");
    if (!f) return BM_UNKNOWN_ZONE;
    int64_t result = BM_UNKNOWN_ZONE;
    if (!fseek(f, 0, SEEK_END)) {
        long size = ftell(f);
        if (size >= 44 && size <= 131072 && !fseek(f, 0, SEEK_SET)) {
            uint8_t *data = malloc((size_t)size);
            if (data && fread(data, 1, (size_t)size, f) == (size_t)size) result = tz_resolve(data, size, wall);
            free(data);
        }
    }
    fclose(f);
    return result;
}
#endif

int64_t bm_zone_time(SLICE(zone), int64_t wall) {
    if (!zone || !zone_len || zone_len >= 128 || zone[0] == '/' || wall < 0 || wall > 106750LL * 1440)
        return BM_UNKNOWN_ZONE;
    char name[128];
    for (size_t i = 0; i < zone_len; ++i) {
        unsigned c = zone[i];
        if (!(c >= 'A' && c <= 'Z') && !(c >= 'a' && c <= 'z') &&
            !(c >= '0' && c <= '9') && c != '_' && c != '-' && c != '+' && c != '/' && c != ' ')
            return BM_UNKNOWN_ZONE;
        name[i] = (char)c;
    }
    name[zone_len] = 0;
    if (!strcmp(name, "UTC") || !strcmp(name, "Etc/UTC") || !strcmp(name, "GMT")) return wall;
    return bm_zone_utc(name, wall);
}
