// Exercise the native encryption boundary without touching a real profile.
#include "../native/private.c"
#include <assert.h>

static uint8_t block[1024];
static size_t used;

int32_t bm_save(int32_t slot, SLICE(data)) {
    assert(slot >= 4608 && slot < 4691 && data_len <= sizeof block);
    if (data_len) memcpy(block, data, data_len);
    used = data_len;
    return 1;
}

int64_t bm_read(int32_t slot, BUFFER(out)) {
    (void)slot;
    if (out && out_len >= used) memcpy(out, block, used);
    return used;
}

int main(void) {
    uint8_t secret[32] = {1}, plain[] = "holiday", result[1024];
    assert(bm_unlock(secret, sizeof secret));
    for (int slot = 4608; slot < 4691; ++slot) {
        assert(bm_private_save(slot, plain, sizeof plain));
        assert(used > sizeof plain && memcmp(block, plain, sizeof plain));
        assert(bm_private_read(slot, result, sizeof result) == sizeof plain);
        assert(!memcmp(result, plain, sizeof plain));
        assert(bm_private_read(slot - 1, result, sizeof result) == -1);
        assert(bm_private_save(slot, NULL, 0) && !used);
    }
    assert(!bm_private_save(4691, plain, sizeof plain));
}
