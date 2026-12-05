#include "Arduino.h"
#include "packet_parser.h"
void PacketParser::onFrame() {
    if (rawLen_ == 0) return;
    int n = CobsCodec::decode(raw_, rawLen_, decoded_, sizeof(decoded_));
    rawLen_ = 0;
    if (n < (int)(PKT_HDR_SIZE + 2)) return;

    PktHeader hdr;
    memcpy(&hdr, decoded_, PKT_HDR_SIZE);
    if (hdr.len > PKT_MAX_PAYLOAD) return;
    if ((size_t)n != PKT_HDR_SIZE + hdr.len + 2) return;

    uint16_t crcCalc = CobsCodec::crc16(decoded_, PKT_HDR_SIZE + hdr.len);
    uint16_t crcRx;
    memcpy(&crcRx, decoded_ + PKT_HDR_SIZE + hdr.len, 2);
    if (crcCalc != crcRx) return;

    PacketView v{ (PktType)hdr.type, hdr.seq, hdr.len,
                  decoded_ + PKT_HDR_SIZE };
    if (cb_) cb_(v);
}


void PacketParser::feedByte(uint8_t b) {
    if (b == 0) {
        onFrame();
        rawLen_ = 0;
        return;
    }
    if (rawLen_ < sizeof(raw_)) raw_[rawLen_++] = b;
    else rawLen_ = 0;   // overflow — drop frame
}

// packet_parser.cpp
size_t buildPacket(PktType type, uint8_t seq,
                   const uint8_t* payload, uint8_t payloadLen,
                   uint8_t* encBuf, size_t encCap) {
    uint8_t raw[PKT_MAX_RAW];
    PktHeader hdr{ (uint8_t)type, seq, payloadLen };
    memcpy(raw, &hdr, PKT_HDR_SIZE);
    memcpy(raw + PKT_HDR_SIZE, payload, payloadLen);
    uint16_t crc = CobsCodec::crc16(raw, PKT_HDR_SIZE + payloadLen);
    memcpy(raw + PKT_HDR_SIZE + payloadLen, &crc, 2);
    size_t rawLen = PKT_HDR_SIZE + payloadLen + 2;

    size_t encLen = CobsCodec::encode(raw, rawLen, encBuf, encCap - 1);
    if (encLen == 0) return 0;
    encBuf[encLen] = 0x00;              // delimiter
    return encLen + 1;
}