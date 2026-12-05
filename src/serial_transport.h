#pragma once
#include "transport.h"
class SerialTransport : public TransportBase {
public:
    SerialTransport() {}
    int read(uint8_t* buf, size_t size, unsigned long timeoutMs) override;
    int write(const uint8_t* buf, size_t size, unsigned long) override;
    int readByte(uint8_t& b) override;
    bool isConnected() const override { return true; }
    
private:
    
};