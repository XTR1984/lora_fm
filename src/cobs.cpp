#include "cobs.h"
#include <string.h>

size_t CobsCodec::encode(const uint8_t* in, size_t inLen,
                         uint8_t* out, size_t outCap) {
    if (outCap == 0) return 0;
    size_t rpos = 0, wpos = 1;
    uint8_t code = 1;

    for (size_t i = 0; i < inLen; ++i) {
        if (in[i] == 0) {
            if (wpos >= outCap) return 0;
            out[rpos] = code;
            rpos = wpos++;
            code = 1;
        } else {
            if (wpos >= outCap) return 0;
            out[wpos++] = in[i];
            if (++code == 0xFF) {
                if (wpos >= outCap) return 0;
                out[rpos] = code;
                rpos = wpos++;
                code = 1;
            }
        }
    }
    if (wpos >= outCap) return 0;
    out[rpos] = code;
    return wpos;   // without trailing 0x00
}

int CobsCodec::decode(const uint8_t* in, size_t inLen,
                      uint8_t* out, size_t outCap) {
    size_t rpos = 0, wpos = 0;
    while (rpos < inLen) {
        uint8_t code = in[rpos++];
        if (code == 0) return -1;
        size_t copy = code - 1;
        if (rpos + copy > inLen) return -1;
        if (wpos + copy > outCap) return -1;
        memcpy(out + wpos, in + rpos, copy);
        wpos += copy;
        rpos += copy;
        if (code != 0xFF && rpos < inLen) {
            if (wpos >= outCap) return -1;
            out[wpos++] = 0;
        }
    }
    return (int)wpos;
}

uint16_t CobsCodec::crc16(const uint8_t* data, size_t len) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint16_t)data[i] << 8;
        for (int b = 0; b < 8; ++b)
            crc = (crc & 0x8000) ? (crc << 1) ^ 0x1021 : (crc << 1);
    }
    return crc;
}