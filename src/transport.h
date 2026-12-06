#pragma once
#include <stdint.h>
#include <stddef.h>

class TransportBase {
public:
    virtual ~TransportBase() = default;
    virtual const char* name() const  =0;
    // Blocking read up to size bytes or until timeout.
    // Returns: >0 bytes read, 0 timeout, -1 disconnect/error.
    virtual int read(uint8_t* buf, size_t size, unsigned long timeoutMs) = 0;

    // Blocking write of all size bytes.
    virtual int write(const uint8_t* buf, size_t size, unsigned long timeoutMs) = 0;
    virtual void disconnect() {}
    virtual bool isConnected() const = 0;

    // Stream interface for the parser (single byte / non-blocking).
    // Returns: 1 — byte available, 0 — no data, -1 — disconnect.
    // virtual int readByte(uint8_t& b) = 0;
};