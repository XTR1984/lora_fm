#pragma once
#include "packet.h"
#include "transport.h"
#include "cobs.h"
#include <functional>

struct PacketView {
    PktType  type;
    uint8_t  seq;
    uint8_t  payloadLen;
    const uint8_t* payload;   // points into the parser's internal buffer
};

using PacketCallback = std::function<void(const PacketView&)>;

class PacketParser {
public:
    void feedByte(uint8_t b);          // called from the read loop
    void setCallback(PacketCallback cb) { cb_ = std::move(cb); }
    //int  readByte(uint8_t& b);         // helper for reception
private:
    uint8_t  raw_[PKT_MAX_ENCODED];
    size_t   rawLen_ = 0;
    uint8_t  decoded_[PKT_MAX_RAW];
    PacketCallback cb_;

    void onFrame();                    // decode + CRC + invoke cb_
};

// Helper: build a frame for sending into encBuf.
// Returns: encoded frame length (without 0x00), 0 on overflow.
size_t buildPacket(PktType type, uint8_t seq,
                   const uint8_t* payload, uint8_t payloadLen,
                   uint8_t* encBuf, size_t encCap);