// The system credential store protects the active account and the key
// for signed-out indexes. The agent process never unlocks either.
#include "bridge.h"
#ifdef _WIN32
#include <bcrypt.h>
#include <wincrypt.h>
#include <dpapi.h>
#else
#include <sodium.h>
#endif

int64_t bm_read(int32_t slot, BUFFER(out));
int32_t bm_save(int32_t slot, SLICE(data));

static uint8_t key[32];
static bool unlocked;

int32_t bm_unlock(SLICE(secret)) {
    wipe((char *)key, sizeof key);
    unlocked = false;
    if (!secret_len) return 1;
    if (secret_len != sizeof key) return 0;
#ifndef _WIN32
    if (sodium_init() < 0) return 0;
#endif
    memcpy(key, secret, sizeof key);
    unlocked = true;
    return 1;
}

// HMAC for the sender's optional open-receipt relay. Both platforms use
// their existing authenticated primitives, with a separate 32-byte key.
int32_t bm_receipt_mac(SLICE(secret), SLICE(data), BUFFER(out)) {
    if (secret_len != 32 || !data_len || data_len > 4096 || out_len != 32) return 0;
#ifdef _WIN32
    BCRYPT_ALG_HANDLE alg = NULL;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, BCRYPT_ALG_HANDLE_HMAC_FLAG) < 0) return 0;
    NTSTATUS result = BCryptHash(alg, (PUCHAR)secret, 32, (PUCHAR)data, (ULONG)data_len, out, 32);
    BCryptCloseAlgorithmProvider(alg, 0);
    return result >= 0;
#else
    return sodium_init() >= 0 && crypto_auth_hmacsha256(out, data, data_len, secret) == 0;
#endif
}

static bool private_slot(int32_t slot) {
    return (slot >= 2048 && slot <= 2054) || (slot >= 4096 && slot < 4608 + 83) ||
           (slot >= 8192 && slot < 65536) ||
           slot == 0 || slot == 2 || slot == 3 || slot == 6 || slot == 7 || slot == 9 ||
           (slot >= 10 && slot < 11 + 1024) || slot >= 65536;
}

#ifdef _WIN32
static DATA_BLOB entropy(int32_t slot, uint8_t buffer[36]) {
    memcpy(buffer, key, sizeof key);
    buffer[32] = (uint8_t)slot;
    buffer[33] = (uint8_t)(slot >> 8);
    buffer[34] = (uint8_t)(slot >> 16);
    buffer[35] = (uint8_t)(slot >> 24);
    return (DATA_BLOB){ slot >= 65536 ? 36 : slot >= 10 ? 34 : 33, buffer };
}

int32_t bm_private_save(int32_t slot, SLICE(data)) {
    if (!private_slot(slot)) return 0;
    if (!data_len) return bm_save(slot, NULL, 0);
    if (!unlocked || data_len > 16 * 1024 * 1024) return 0;
    uint8_t salt[36];
    DATA_BLOB aad = entropy(slot, salt);
    DATA_BLOB plain = { (DWORD)data_len, (BYTE *)data }, sealed = {0};
    int ok = CryptProtectData(&plain, L"Boltmail", &aad, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &sealed);
    wipe((char *)salt, sizeof salt);
    if (!ok) return 0;
    ok = bm_save(slot, sealed.pbData, sealed.cbData);
    LocalFree(sealed.pbData);
    return ok;
}

static int64_t unseal(int32_t slot, uint8_t *sealed, size_t size, BUFFER(out)) {
    uint8_t salt[36];
    DATA_BLOB aad = entropy(slot, salt);
    DATA_BLOB input = { (DWORD)size, sealed }, plain = {0};
    int ok = CryptUnprotectData(&input, NULL, &aad, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &plain);
    wipe((char *)salt, sizeof salt);
    if (!ok) return -1;
    size_t written = copy_out(out, out_len, plain.pbData, plain.cbData);
    wipe((char *)plain.pbData, plain.cbData);
    LocalFree(plain.pbData);
    return (int64_t)written;
}
#else
enum { NONCE = crypto_aead_xchacha20poly1305_ietf_NPUBBYTES, TAG = crypto_aead_xchacha20poly1305_ietf_ABYTES };
_Static_assert(sizeof key == crypto_aead_xchacha20poly1305_ietf_KEYBYTES, "storage key length");

int32_t bm_private_save(int32_t slot, SLICE(data)) {
    if (!private_slot(slot)) return 0;
    if (!data_len) return bm_save(slot, NULL, 0);
    if (!unlocked || data_len > 16 * 1024 * 1024 - NONCE - TAG) return 0;
    const uint8_t domain[] = { 'B', 'M', 1, (uint8_t)slot, (uint8_t)(slot >> 8),
        (uint8_t)(slot >> 16), (uint8_t)(slot >> 24) };
    uint8_t *sealed = malloc(data_len + NONCE + TAG);
    if (!sealed) return 0;
    randombytes_buf(sealed, NONCE);
    unsigned long long bytes = 0;
    int ok = !crypto_aead_xchacha20poly1305_ietf_encrypt(sealed + NONCE, &bytes, data, data_len,
        domain, slot >= 65536 ? sizeof domain : slot >= 10 ? 5 : 4, NULL, sealed, key);
    if (ok) ok = bm_save(slot, sealed, NONCE + (size_t)bytes);
    free(sealed);
    return ok;
}

static int64_t unseal(int32_t slot, uint8_t *sealed, size_t size, BUFFER(out)) {
    if (size < NONCE + TAG || out_len < size - NONCE - TAG) return -1;
    const uint8_t domain[] = { 'B', 'M', 1, (uint8_t)slot, (uint8_t)(slot >> 8),
        (uint8_t)(slot >> 16), (uint8_t)(slot >> 24) };
    unsigned long long bytes = 0;
    if (crypto_aead_xchacha20poly1305_ietf_decrypt(out, &bytes, NULL, sealed + NONCE,
            size - NONCE, domain, slot >= 65536 ? sizeof domain : slot >= 10 ? 5 : 4, sealed, key) != 0) return -1;
    return (int64_t)bytes;
}
#endif

int64_t bm_private_read(int32_t slot, BUFFER(out)) {
    if (!unlocked || !private_slot(slot)) return -1;
    int64_t n = bm_read(slot, NULL, 0);
    if (n <= 0 || !out_len) return n;
    uint8_t *data = malloc((size_t)n);
    if (!data) return -1;
    int64_t result = -1;
    if (bm_read(slot, data, (size_t)n) == n) result = unseal(slot, data, (size_t)n, out, out_len);
    free(data);
    return result;
}

// Called on the main thread before a transfer starts. Workers never race a
// sign-out to read the current key. They wipe their own copy on completion.
bool bm_part_key(uint8_t out[32]) {
    if (!unlocked) return false;
    memcpy(out, key, sizeof key);
    return true;
}
