#pragma once
#include "transport.h"
#include <stdint.h>
#include <stddef.h>

class TcpTransport : public TransportBase {
public:
    TcpTransport(int listenPort);
    ~TcpTransport() override;

    // Start listening. Returns true on success.
    
    const char* name() const override { return "TCP"; }
    bool begin();

    // Block until a client connects or timeout. Returns true on success.
    bool waitClient(unsigned long timeoutMs);

    // TransportBase
    int  read(uint8_t* buf, size_t size, unsigned long timeoutMs) override;
    int  write(const uint8_t* buf, size_t size, unsigned long timeoutMs) override;
    int  readByte(uint8_t& b) override;
    void disconnect() override { close(); }
    bool isConnected() const override { return sock_ >= 0; }
    bool tryAccept();   
    void close();
    void closeListen();

private:
    int listenPort_;
    int listenSock_ = -1;
    int sock_       = -1;

    int  doRead(uint8_t* buf, size_t size, unsigned long timeoutMs);
    int  doWrite(const uint8_t* buf, size_t size, unsigned long timeoutMs);
    bool waitReadable(unsigned long timeoutMs);
    bool waitWritable(unsigned long timeoutMs);
};