#pragma once
#include <stdint.h>

enum class CmdId : uint8_t {
    Init     = 1,   // bitrate only
    SetFreq  = 2,   // freq
    SetPower = 3,   // power
    Read     = 4,   // rate, format
    Write    = 5,   // rate, format
    Carrier  = 6,   //
    Stop     = 7,
    GetRSSI  = 8
};

enum class CmdStatus : uint8_t {
    Ok    = 0,
    Busy  = 1,
    Error = 2,
};

// Stream format byte (used by Read/Write)
enum class StreamFormat : uint8_t {
    Pcm   = 0,   // unsigned 8-bit mono
    Adpcm = 1,   // reserved
    Opus  = 2,   // reserved
};