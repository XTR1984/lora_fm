#include "btspp_transport.h"

int BtSppTransport::read(uint8_t* buf, size_t size, unsigned long timeoutMs) {
    unsigned long start = millis();
    size_t n = 0;
    while (n < size) {
        int avail = bt_.available();
        if (avail > 0) {
            size_t want = size - n;
            if ((size_t)avail < want) want = avail;
            n += bt_.readBytes(buf + n, want);
            start = millis();
        } else {
            if (millis() - start >= timeoutMs)
                return (n > 0) ? (int)n : 0;
            delay(1);
        }
    }
    return (int)n;
}

int BtSppTransport::write(const uint8_t* buf, size_t size, unsigned long) {
    size_t written = bt_.write(buf, size);
    bt_.flush();
    return (int)written;
}

// int BtSppTransport::readByte(uint8_t& b) {
//     if (bt_.available() <= 0) return 0;
//     int v = bt_.read();
//     if (v < 0) return 0;
//     b = (uint8_t)v;
//     return 1;
// }