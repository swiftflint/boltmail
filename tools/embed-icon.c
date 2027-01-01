// Build-time helper for Blood 0.0.30. Keep Blood's application manifest
// and append a Windows icon group using only the Windows SDK.
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

static uint8_t ico[1024 * 1024];
static uint8_t group[6 + 14 * 32];

int main(int argc, char **argv) {
    if (argc != 3) return 1;
    FILE *f = fopen(argv[2], "rb");
    if (!f) return 1;
    size_t n = fread(ico, 1, sizeof(ico), f);
    int complete = feof(f) && !ferror(f);
    fclose(f);
    if (!complete || n < 6 || memcmp(ico, "\0\0\1\0", 4)) return 1;
    unsigned count = ico[4] + 256u * ico[5];
    if (!count || count > 32 || n < 6 + 16 * count) return 1;
    memcpy(group, ico, 6);
    HANDLE update = BeginUpdateResourceA(argv[1], FALSE);
    if (!update) return 1;
    BOOL ok = TRUE;
    for (unsigned i = 0; i < count && ok; ++i) {
        uint8_t *src = ico + 6 + i * 16;
        uint8_t *dst = group + 6 + i * 14;
        memcpy(dst, src, 12);
        dst[12] = (uint8_t)(i + 1);
        uint32_t bytes, offset;
        memcpy(&bytes, src + 8, 4);
        memcpy(&offset, src + 12, 4);
        ok = offset >= 6 + 16 * count && offset < n && bytes && bytes <= n - offset &&
             UpdateResourceW(update, RT_ICON, MAKEINTRESOURCEW(i + 1), 0, ico + offset, bytes);
    }
    if (ok) ok = UpdateResourceW(update, RT_GROUP_ICON, MAKEINTRESOURCEW(1), 0, group, 6 + 14 * count);
    if (!EndUpdateResourceW(update, !ok) || !ok) return 1;
    return 0;
}
