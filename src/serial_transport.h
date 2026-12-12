#pragma once
#include "transport.h"
#include <Arduino.h>

class SerialTransport : public TransportBase {
public:
    explicit SerialTransport(HardwareSerial& uart) : uart_(uart) {}

    int  read(uint8_t* buf, size_t size, unsigned long timeoutMs) override;
    int  write(const uint8_t* buf, size_t size, unsigned long) override;
//    int  readByte(uint8_t& b);
    bool isConnected() const override { return true; }
    void disconnect() override {}
    const char* name() const override { return "Serial"; }

private:
    HardwareSerial& uart_;
};