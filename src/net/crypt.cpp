/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "crypt.h"
#pragma comment(lib, "bcrypt.lib")

namespace net {
namespace {
void must(NTSTATUS s, const char* what) { if (s < 0) { fprintf(stderr, "[net] %s: %08lX\n", what, (unsigned long)s); abort(); } }
BCRYPT_ALG_HANDLE ecdh() { static BCRYPT_ALG_HANDLE h = [] { BCRYPT_ALG_HANDLE a; must(BCryptOpenAlgorithmProvider(&a, BCRYPT_ECDH_P256_ALGORITHM, nullptr, 0), "ECDH"); return a; }(); return h; }
BCRYPT_ALG_HANDLE aes() { static BCRYPT_ALG_HANDLE h = [] { BCRYPT_ALG_HANDLE a; must(BCryptOpenAlgorithmProvider(&a, BCRYPT_AES_ALGORITHM, nullptr, 0), "AES"); must(BCryptSetProperty(a, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_GCM, sizeof BCRYPT_CHAIN_MODE_GCM, 0), "GCM"); return a; }(); return h; }
BCRYPT_ALG_HANDLE mac() { static BCRYPT_ALG_HANDLE h = [] { BCRYPT_ALG_HANDLE a; must(BCryptOpenAlgorithmProvider(&a, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG), "HMAC"); return a; }(); return h; }
struct Blob { BCRYPT_ECCKEY_BLOB h; uint8_t xy[64]; };
}
void random_bytes(void* p, size_t n) { must(BCryptGenRandom(nullptr, (PUCHAR)p, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG), "random numbers"); }
void hmac(const void* key, size_t key_n, const void* data, size_t n, uint8_t out[32])
{
    BCRYPT_HASH_HANDLE h; must(BCryptCreateHash(mac(), &h, nullptr, 0, (PUCHAR)key, (ULONG)key_n, 0), "HMAC");
    must(BCryptHashData(h, (PUCHAR)data, (ULONG)n, 0), "HMAC"); must(BCryptFinishHash(h, out, 32, 0), "HMAC"); BCryptDestroyHash(h);
}

Keys::Keys()
{
    BCRYPT_KEY_HANDLE k; must(BCryptGenerateKeyPair(ecdh(), &k, 256, 0), "key pair"); must(BCryptFinalizeKeyPair(k, 0), "key pair"); key_ = k;
    Blob b; ULONG n; must(BCryptExportKey(k, nullptr, BCRYPT_ECCPUBLIC_BLOB, (PUCHAR)&b, sizeof b, &n, 0), "public key"); memcpy(pub_, b.xy, 64);
}
Keys::~Keys() { if (key_) BCryptDestroyKey((BCRYPT_KEY_HANDLE)key_); }
bool Keys::agree(const uint8_t other[64], uint8_t secret[32]) const
{
    Blob b; b.h.dwMagic = BCRYPT_ECDH_PUBLIC_P256_MAGIC; b.h.cbKey = 32; memcpy(b.xy, other, 64);
    BCRYPT_KEY_HANDLE k; if (BCryptImportKeyPair(ecdh(), nullptr, BCRYPT_ECCPUBLIC_BLOB, &k, (PUCHAR)&b, sizeof b, 0) < 0) return false;      /* looks whether the point is on the curve */
    BCRYPT_SECRET_HANDLE s; bool ok = BCryptSecretAgreement((BCRYPT_KEY_HANDLE)key_, k, &s, 0) >= 0; BCryptDestroyKey(k); if (!ok) return false;
    BCryptBuffer how = { sizeof BCRYPT_SHA256_ALGORITHM, KDF_HASH_ALGORITHM, (PVOID)BCRYPT_SHA256_ALGORITHM }; BCryptBufferDesc d = { BCRYPTBUFFER_VERSION, 1, &how }; ULONG n = 0;
    ok = BCryptDeriveKey(s, BCRYPT_KDF_HASH, &d, secret, 32, &n, 0) >= 0 && n == 32; BCryptDestroySecret(s); return ok;
}

Box::~Box() { if (key_) BCryptDestroyKey((BCRYPT_KEY_HANDLE)key_); }
void Box::set(const uint8_t key[16]) { if (key_) BCryptDestroyKey((BCRYPT_KEY_HANDLE)key_); BCRYPT_KEY_HANDLE k; must(BCryptGenerateSymmetricKey(aes(), &k, nullptr, 0, (PUCHAR)key, 16, 0), "AES key"); key_ = k; }
static BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info(uint8_t nonce[12], uint64_t counter, const uint8_t* head, size_t head_n, uint8_t* tag)
{
    memset(nonce, 0, 12); for (int i = 0; i < 8; i++) nonce[4 + i] = (uint8_t)(counter >> (56 - 8 * i));
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO m; BCRYPT_INIT_AUTH_MODE_INFO(m); m.pbNonce = nonce; m.cbNonce = 12; m.pbAuthData = (PUCHAR)head; m.cbAuthData = (ULONG)head_n; m.pbTag = tag; m.cbTag = Box::TAG; return m;
}
bool Box::seal(uint64_t counter, const uint8_t* head, size_t head_n, const uint8_t* in, size_t n, uint8_t* out) const
{
    uint8_t nonce[12]; auto m = info(nonce, counter, head, head_n, out + n); ULONG got = 0;
    return key_ && BCryptEncrypt((BCRYPT_KEY_HANDLE)key_, (PUCHAR)in, (ULONG)n, &m, nullptr, 0, out, (ULONG)n, &got, 0) >= 0 && got == n;
}
bool Box::open(uint64_t counter, const uint8_t* head, size_t head_n, const uint8_t* in, size_t n, uint8_t* out) const
{
    if (!key_ || n < TAG) return false; n -= TAG; uint8_t nonce[12]; auto m = info(nonce, counter, head, head_n, (uint8_t*)in + n); ULONG got = 0;
    return BCryptDecrypt((BCRYPT_KEY_HANDLE)key_, (PUCHAR)in, (ULONG)n, &m, nullptr, 0, out, (ULONG)n, &got, 0) >= 0 && got == n;
}
}
