#pragma once
#include "transport.h"
class BtSppTransport : public TransportBase {
public:
    BtSppTransport();                 // wrapper over ESP-IDF Bluedroid SPP
    bool start(const char* name);     // initialize SPP server
    bool waitClient(unsigned long timeoutMs);
    int read(uint8_t*, size_t, unsigned long) override;
    int write(const uint8_t*, size_t, unsigned long) override;
    int readByte(uint8_t&) override;
    bool isConnected() const override { return connected_; }
private:
    volatile bool connected_ = false;
    // ... Bluedroid queues/handles
};