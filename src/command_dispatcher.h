#pragma once
#include "cmd_ids.h"
#include "radio.h"
#include "app_state.h"
#include "packet.h"
#include <stdint.h>


class CommandDispatcher {
public:
    CommandDispatcher(RadioDriver& radio, AppState& state)
        : radio(radio), state(state) {}

    // Parses payload, executes the command, writes ACK payload.
    // Returns true if the payload was a valid command.
    // outLen includes cmdId + status + optional text.
    bool handle(const uint8_t* payload, uint16_t len,
                uint8_t* out, uint16_t& outLen);

    // Set by App: called when a Stop command is received,
    // so App can release the active channel.
    void setOnStop(void (*cb)(void*), void* ctx) {
        onStop_ = cb; onStopCtx_ = ctx;
    }

private:
    RadioDriver& radio;
    AppState&    state;
    void (*onStop_)(void*) = nullptr;
    void* onStopCtx_ = nullptr;

    bool dispatch(CmdId id, const uint8_t* args, uint16_t n,
                  uint8_t* out, uint16_t& outLen);

    void cmdInit(const uint8_t* a, uint16_t n, uint8_t* out, uint16_t& o);
    void cmdSetFreq(const uint8_t* a, uint16_t n, uint8_t* out, uint16_t& o);
    void cmdSetPower(const uint8_t* a, uint16_t n, uint8_t* out, uint16_t& o);;
    void cmdRead(const uint8_t* a, uint16_t n, uint8_t* out, uint16_t& o);
    void cmdWrite(const uint8_t* a, uint16_t n, uint8_t* out, uint16_t& o);
    void cmdCarrier(const uint8_t* a, uint16_t n, uint8_t* out, uint16_t& o);
    void cmdStop(const uint8_t* a, uint16_t n, uint8_t* out, uint16_t& o);
    void cmdGetRSSI(const uint8_t* a, uint16_t n, uint8_t* out, uint16_t& o);
};