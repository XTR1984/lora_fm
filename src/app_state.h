#pragma once
#include "cmd_ids.h"
#include "pins.h"
#include <Arduino.h>

struct AppState {
    volatile bool tx_active = false;
    volatile bool rx_active = false;
    volatile bool carrierOn = false;
    volatile bool do_quit   = false;
    bool led_state = false;


    int          rate     = 8000;      // sample rate for RX/TX
    int          bitrate  = 48000;     // radio bitrate (set by Init)
    uint32_t     freq     = 0;         // last SetFreq
    int8_t       power    = 2;         // last SetPower
    StreamFormat format   = StreamFormat::Pcm;

    uint32_t txBytes = 0;
    uint32_t carrierDeadline = 0;   // millis() when carrier must turn off
    void resetAudio() { txBytes = 0; }
    void ledOn()  {led_state = true; digitalWrite(LED, led_state ); };
    void ledOff() {led_state = false; digitalWrite(LED, led_state); };
    void ledToggle() {led_state = !led_state; digitalWrite(LED, led_state); };
};
