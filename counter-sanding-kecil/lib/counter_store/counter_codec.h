#pragma once
#include <stddef.h>
#include <stdint.h>

// Bentuk byte counter di penyimpanan (14 byte, little-endian):
//   [0] 'C'  [1] '1' (versi)  [2..5] hasil  [6..9] modal  [10..13] CRC32 dari byte 0..9
// CRC menolak data setengah tertulis atau rusak; penanda versi menolak blob milik hal lain.
namespace CounterCodec
{
    constexpr size_t SIZE = 14;

    uint32_t crc32(const uint8_t *data, size_t length); // CRC-32/ISO-HDLC (zlib)
    void encode(uint32_t hasil, uint32_t modal, uint8_t out[SIZE]);
    // false bila penanda, versi, atau CRC tidak cocok; hasil/modal tidak diubah.
    bool decode(const uint8_t in[SIZE], uint32_t &hasil, uint32_t &modal);
} // namespace CounterCodec