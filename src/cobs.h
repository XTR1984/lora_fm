#pragma once
#include <stdint.h>
#include <stddef.h>

class CobsCodec {
public:
    // Returns: encoded length without trailing 0x00,
    // or 0 on out-buffer overflow.
    static size_t encode(const uint8_t* in, size_t inLen,
                         uint8_t* out, size_t outCap);

    // Decodes a single frame (without the 0x00 delimiter).
    // Returns: decoded length, or -1 on error.
    static int decode(const uint8_t* in, size_t inLen,
                      uint8_t* out, size_t outCap);

    // CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF, no reflect, xorout 0
    static uint16_t crc16(const uint8_t* data, size_t len);
};