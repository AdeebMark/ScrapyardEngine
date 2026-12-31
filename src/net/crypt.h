/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Keys and sealed packets of the players' network, all by Windows' own CNG: ECDH on P-256, HMAC-SHA256, AES-128-GCM. */
#pragma once
#include <cstdint>
#include <cstddef>
#include <vector>

namespace net {
void random_bytes(void* p, size_t n);
void hmac(const void* key, size_t key_n, const void* data, size_t n, uint8_t out[32]);

/* A key pair for as long as the program runs. */
class Keys {
public:
    Keys(); ~Keys(); Keys(const Keys&) = delete; Keys& operator=(const Keys&) = delete;
    const uint8_t* open_half() const { return pub_; }                      /* 64 bytes, for the others */
    bool agree(const uint8_t other[64], uint8_t secret[32]) const;          /* false: that is no key */
private:
    void* key_ = nullptr; uint8_t pub_[64]{};
};

/* One direction between two players. The counter must never come twice with the same key. */
class Box {
public:
    enum { TAG = 16 };
    Box() = default; ~Box(); Box(const Box&) = delete; Box& operator=(const Box&) = delete;
    void set(const uint8_t key[16]);
    bool seal(uint64_t counter, const uint8_t* head, size_t head_n, const uint8_t* in, size_t n, uint8_t* out) const;      /* out: n + TAG */
    bool open(uint64_t counter, const uint8_t* head, size_t head_n, const uint8_t* in, size_t n, uint8_t* out) const;      /* n with the TAG; out: n - TAG */
private:
    void* key_ = nullptr;
};
}
