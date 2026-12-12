#pragma once
#include "transport.h"
#include "BluetoothSerial.h"

class BtSppTransport : public TransportBase {
public:
    explicit BtSppTransport(BluetoothSerial& bt) : bt_(bt) {}

    int  read(uint8_t* buf, size_t size, unsigned long timeoutMs) override;
    int  write(const uint8_t* buf, size_t size, unsigned long) override;
//    int  readByte(uint8_t& b) override;
    bool isConnected() const override { return bt_.hasClient(); }
    void disconnect() override { bt_.disconnect(); }
    const char* name() const override { return "BT"; }

    // BT-specific
    bool begin(const char* name) { return bt_.begin(name); }

private:
    BluetoothSerial& bt_;
};