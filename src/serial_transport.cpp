#include "serial_transport.h"

int SerialTransport::read(uint8_t* buf, size_t size, unsigned long timeoutMs) {
    unsigned long start = millis();
    size_t n = 0;
    while (n < size) {
        int avail = uart_.available();
        if (avail > 0) {
            size_t want = size - n;
            if ((size_t)avail < want) want = avail;
            n += uart_.readBytes(buf + n, want);
            start = millis();
        } else {
            if (millis() - start >= timeoutMs)
                return (n > 0) ? (int)n : 0;
            delay(1);
        }
    }
    return (int)n;
}

int SerialTransport::write(const uint8_t* buf, size_t size, unsigned long) {
    size_t written = uart_.write(buf, size);
    uart_.flush();
    return (int)written;
}

// int SerialTransport::readByte(uint8_t& b) {
//     if (uart_.available() <= 0) return 0;
//     int v = uart_.read();
//     if (v < 0) return 0;
//     b = (uint8_t)v;
//     return 1;
// }