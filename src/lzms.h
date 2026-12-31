/* Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md */
/* Packed data of Windows' Compression API with LZMS, without Windows (Wine lacks it). lzms_unpack reads what Compress has made; lzms_wrap makes a
 * packet of the same form that any Windows can read, with its blocks kept as they are. */
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
bool lzms_unpack(const uint8_t* in, size_t n, uint8_t* out, size_t size);      /* true: exactly `size` bytes came out */
std::vector<uint8_t> lzms_wrap(const uint8_t* in, size_t n);
