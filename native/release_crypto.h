#pragma once
#include "release.h"

// The private release signer is held by GitHub Actions. Only this public
// RSA-3072 verification key (PKCS #1 DER) is part of the application.
static const uint8_t release_key[] = {
#embed "../assets/release-public.der"
};

#if defined(_WIN32)
#include <bcrypt.h>
#include <wincrypt.h>
typedef struct { BCRYPT_ALG_HANDLE alg; BCRYPT_HASH_HANDLE hash; } ReleaseHash;
static bool hash_start(ReleaseHash *h) {
    return BCryptOpenAlgorithmProvider(&h->alg,BCRYPT_SHA256_ALGORITHM,NULL,0)>=0 &&
           BCryptCreateHash(h->alg,&h->hash,NULL,0,NULL,0,0)>=0;
}
static bool hash_add(ReleaseHash *h, Bytes data, size_t n) {
    return n<=UINT32_MAX && BCryptHashData(h->hash,(PUCHAR)data,(ULONG)n,0)>=0;
}
static bool hash_result(ReleaseHash *h, uint8_t sum[32]) {
    return BCryptFinishHash(h->hash,sum,32,0)>=0;
}
static void hash_close(ReleaseHash *h) {
    if (h->hash) BCryptDestroyHash(h->hash);
    if (h->alg) BCryptCloseAlgorithmProvider(h->alg,0);
}

static bool verify_channel(Bytes packet) {
    BCRYPT_ALG_HANDLE alg=NULL;
    BCRYPT_KEY_HANDLE key=NULL;
    BCRYPT_PKCS1_PADDING_INFO padding = {BCRYPT_SHA256_ALGORITHM};
    DWORD size=0;
    uint8_t *blob=NULL, digest[32];
    ReleaseHash hash={0};
    bool ok=hash_start(&hash) && hash_add(&hash,packet,BM_DESCRIPTOR) && hash_result(&hash,digest) &&
        CryptDecodeObjectEx(X509_ASN_ENCODING,CNG_RSA_PUBLIC_KEY_BLOB,release_key,sizeof release_key,
                            CRYPT_DECODE_ALLOC_FLAG,NULL,&blob,&size) &&
        BCryptOpenAlgorithmProvider(&alg,BCRYPT_RSA_ALGORITHM,NULL,0)>=0 &&
        BCryptImportKeyPair(alg,NULL,BCRYPT_RSAPUBLIC_BLOB,&key,blob,size,0)>=0 &&
        BCryptVerifySignature(key,&padding,digest,sizeof digest,(PUCHAR)packet+BM_DESCRIPTOR,
                              BM_SIGNATURE,BCRYPT_PAD_PKCS1)>=0;
    hash_close(&hash);
    if (blob) LocalFree(blob);
    if (key) BCryptDestroyKey(key);
    if (alg) BCryptCloseAlgorithmProvider(alg,0);
    return ok;
}
#elif defined(__APPLE__)
#include <CommonCrypto/CommonDigest.h>
#include <Security/Security.h>
typedef CC_SHA256_CTX ReleaseHash;
static bool hash_start(ReleaseHash *h) { return CC_SHA256_Init(h)==1; }
static bool hash_add(ReleaseHash *h, Bytes data, size_t n) {
    return n<=UINT32_MAX && CC_SHA256_Update(h,data,(CC_LONG)n)==1;
}
static bool hash_result(ReleaseHash *h, uint8_t sum[32]) { return CC_SHA256_Final(sum,h)==1; }
static void hash_close(ReleaseHash *h) { (void)h; }

static bool verify_channel(Bytes packet) {
    const void *keys[]={kSecAttrKeyType,kSecAttrKeyClass};
    const void *values[]={kSecAttrKeyTypeRSA,kSecAttrKeyClassPublic};
    CFDictionaryRef attributes=CFDictionaryCreate(NULL,keys,values,2,&kCFTypeDictionaryKeyCallBacks,
                                                 &kCFTypeDictionaryValueCallBacks);
    CFDataRef bytes=CFDataCreate(NULL,release_key,sizeof release_key);
    SecKeyRef key=bytes && attributes ? SecKeyCreateWithData(bytes,attributes,NULL) : NULL;
    CFDataRef data=CFDataCreate(NULL,packet,BM_DESCRIPTOR);
    CFDataRef signature=CFDataCreate(NULL,packet+BM_DESCRIPTOR,BM_SIGNATURE);
    bool ok=key && data && signature && SecKeyVerifySignature(key,
        kSecKeyAlgorithmRSASignatureMessagePKCS1v15SHA256,data,signature,NULL);
    if (signature) CFRelease(signature);
    if (data) CFRelease(data);
    if (key) CFRelease(key);
    if (bytes) CFRelease(bytes);
    if (attributes) CFRelease(attributes);
    return ok;
}
#else
#include <mbedtls/pk.h>
#include <sodium.h>
typedef crypto_hash_sha256_state ReleaseHash;
static bool hash_start(ReleaseHash *h) { return crypto_hash_sha256_init(h)==0; }
static bool hash_add(ReleaseHash *h, Bytes data, size_t n) { return crypto_hash_sha256_update(h,data,n)==0; }
static bool hash_result(ReleaseHash *h, uint8_t sum[32]) { return crypto_hash_sha256_final(h,sum)==0; }
static void hash_close(ReleaseHash *h) { (void)h; }

static bool verify_channel(Bytes packet) {
    uint8_t digest[32];
    mbedtls_pk_context key;
    mbedtls_pk_init(&key);
    bool ok=!crypto_hash_sha256(digest,packet,BM_DESCRIPTOR) &&
            !mbedtls_pk_parse_public_key(&key,release_key,sizeof release_key) &&
            mbedtls_pk_can_do(&key,MBEDTLS_PK_RSA) &&
            !mbedtls_pk_verify(&key,MBEDTLS_MD_SHA256,digest,sizeof digest,packet+BM_DESCRIPTOR,BM_SIGNATURE);
    mbedtls_pk_free(&key);
    return ok;
}
#endif
