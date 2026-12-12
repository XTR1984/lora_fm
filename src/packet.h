#pragma once
#include <stdint.h>
#include <stddef.h>

// ---------- Packet types ----------
enum class PktType : uint8_t {
    Cmd    = 0x01,   // command, requires ACK
    Ack    = 0x02,   // response/ACK to a command
    Rep    = 0x03,   // report
    Pcm    = 0x0F,   // 8 bit LPCM, 
    Adpcm  = 0x10,   // IMA ADPCM audio frame
    Opus   = 0x11,   // reserved
};

// ---------- Header before COBS ----------
// Type(1) + Seq(1) + Payload(1..240) + CRC16(2)
#pragma pack(push, 1)
struct PktHeader {
    uint8_t  type;    // PktType
    uint8_t  seq;
    uint8_t len;     // payload length, 0..240 
};
#pragma pack(pop)

static constexpr size_t PKT_MAX_PAYLOAD = 240;
static constexpr size_t PKT_HDR_SIZE    = sizeof(PktHeader);   // 4 now
static constexpr size_t PKT_MAX_RAW     = PKT_HDR_SIZE + PKT_MAX_PAYLOAD + 2; // +CRC
// COBS overhead: 1 code byte per up to 254 data bytes + 0x00 delimiter
static constexpr size_t PKT_MAX_ENCODED = PKT_MAX_RAW + PKT_MAX_RAW / 254 + 2;