#include "command_dispatcher.h"
#include <string.h>
#include <stdio.h>

// Helper: write [cmdId][status][text] into out, return length.
static uint16_t ack(uint8_t* out, CmdId id, CmdStatus st,
                    const char* text = nullptr) {
    out[0] = (uint8_t)id;
    out[1] = (uint8_t)st;
    uint16_t n = 2;
    if (text) {
        size_t t = strlen(text);
        if (t > PKT_MAX_PAYLOAD - 2) t = PKT_MAX_PAYLOAD - 2;
        memcpy(out + 2, text, t);
        n += (uint16_t)t;
    }
    return n;
}

static inline uint32_t rd_u32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

bool CommandDispatcher::handle(const uint8_t* payload, uint16_t len,
                               uint8_t* out, uint16_t& outLen) {
    if (len < 1) return false;
    CmdId id = (CmdId)payload[0];
    const uint8_t* args = payload + 1;
    uint16_t n = len - 1;

    outLen = 0;
    return dispatch(id, args, n, out, outLen);
}

bool CommandDispatcher::dispatch(CmdId id, const uint8_t* a, uint16_t n,
                                 uint8_t* out, uint16_t& o) {
    switch (id) {
    case CmdId::Init:     cmdInit(a, n, out, o);     return true;
    case CmdId::SetFreq:  cmdSetFreq(a, n, out, o);  return true;
    case CmdId::SetPower: cmdSetPower(a, n, out, o); return true;
    case CmdId::Read:     cmdRead(a, n, out, o);     return true;
    case CmdId::Write:    cmdWrite(a, n, out, o);    return true;
    case CmdId::Carrier:  cmdCarrier(a, n, out, o);  return true;
    case CmdId::Stop:     cmdStop(a, n, out, o);     return true;
    case CmdId::GetRSSI:  cmdGetRSSI(a, n, out, o);  return true;
    default:
        o = ack(out, id, CmdStatus::Error, "unknown cmd");
        return true;
    }
}

void CommandDispatcher::cmdInit(const uint8_t* a, uint16_t n,
                                uint8_t* out, uint16_t& o) {
    if (n < 4) { o = ack(out, CmdId::Init, CmdStatus::Error, "args"); return; }

    int32_t bitrate = (int32_t)rd_u32(a);

    radio.init();
    if (radio.getVersion() != 0x12) {
        o = ack(out, CmdId::Init, CmdStatus::Error, "version");
        return;
    }
    state.bitrate = bitrate;
    radio.setBitrate(bitrate);

    o = ack(out, CmdId::Init, CmdStatus::Ok);
}


void CommandDispatcher::cmdSetFreq(const uint8_t* a, uint16_t n,
                                   uint8_t* out, uint16_t& o) {
    if (n < 4) { o = ack(out, CmdId::SetFreq, CmdStatus::Error, "args"); return; }
    uint32_t freq = rd_u32(a);
    radio.standby();
    radio.setFreq(freq);
    state.freq = freq;
    o = ack(out, CmdId::SetFreq, CmdStatus::Ok);
}


void CommandDispatcher::cmdSetPower(const uint8_t* a, uint16_t n,
                                    uint8_t* out, uint16_t& o) {
    if (n < 1) { o = ack(out, CmdId::SetPower, CmdStatus::Error, "args"); return; }
    int8_t power = (int8_t)a[0];
    radio.standby();
    radio.setPower(power);
    state.power = power;
    o = ack(out, CmdId::SetPower, CmdStatus::Ok);
}

void CommandDispatcher::cmdRead(const uint8_t* a, uint16_t n,
                                uint8_t* out, uint16_t& o) {
    if (n < 5) { o = ack(out, CmdId::Read, CmdStatus::Error, "args"); return; }
    int32_t rate = (int32_t)rd_u32(a);
    StreamFormat fmt = (StreamFormat)a[4];

    if (fmt != StreamFormat::Pcm) {
        o = ack(out, CmdId::Read, CmdStatus::Error, "format");
        return;
    }

    state.rate   = rate;
    state.format = fmt;

    radio.beginRx(rate);
    o = ack(out, CmdId::Read, CmdStatus::Ok, "rx");
}

void CommandDispatcher::cmdWrite(const uint8_t* a, uint16_t n,
                                 uint8_t* out, uint16_t& o) {
    if (n < 5) { o = ack(out, CmdId::Write, CmdStatus::Error, "args"); return; }
    int32_t rate = (int32_t)rd_u32(a);
    StreamFormat fmt = (StreamFormat)a[4];

    if (fmt != StreamFormat::Pcm) {
        o = ack(out, CmdId::Write, CmdStatus::Error, "format");
        return;
    }

    state.rate   = rate;
    state.format = fmt;

    radio.beginTx(rate);

    o = ack(out, CmdId::Write, CmdStatus::Ok, "tx");
}


void CommandDispatcher::cmdCarrier(const uint8_t* a, uint16_t n,
                                   uint8_t* out, uint16_t& o) {
    state.carrierOn = true;
    state.carrierDeadline = millis() + 5000;
    state.ledOn();
    radio.beginCarrier();                       // pure carrier

    o = ack(out, CmdId::Carrier, CmdStatus::Ok, "carrier on");
}


void CommandDispatcher::cmdStop(const uint8_t* a, uint16_t n,
                                uint8_t* out, uint16_t& o) {
    state.tx_active    = false;
    state.rx_active    = false;
    state.carrierOn    = false;
    state.ledOff();
    radio.stop();

    o = ack(out, CmdId::Stop, CmdStatus::Ok, "stopped");

    // Let App release the active channel.
    if (onStop_) onStop_(onStopCtx_);
}

void CommandDispatcher::cmdGetRSSI(const uint8_t* a, uint16_t n,
                                   uint8_t* out, uint16_t& o) {
    if (n < 4) { o = ack(out, CmdId::GetRSSI, CmdStatus::Error, "args"); return; }

    uint32_t freq = rd_u32(a);
    state.freq = freq;

    int16_t rssi = radio.getRSSI(freq);   // also ends stream and returns to standby

    // Binary answer: [cmdId][status][rssi:int8] -- must match python Device.get_rssi
    out[0] = (uint8_t)CmdId::GetRSSI;
    out[1] = (uint8_t)CmdStatus::Ok;
    out[2] = (uint8_t)rssi;               // -90 -> 0xA6, python reads it as <b
    o = 3;
}