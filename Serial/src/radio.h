#pragma once
#include <SX127x.h>
#include "SX127x_register.h"
#include "pins.h"

void ARDUINO_ISR_ATTR fm_timer_handler();
void radio_init();
void radio_stop();
void radio_reset();
void radio_set_freq(int freq1);
void radio_set_rate(int rate);
void radio_set_bitrate(int bitrate);
void radio_rxmode();
void radio_txmode();
void radio_set_power(int pwr);
char radio_get_version();
int radio_wait_ready();
void radio_swap_buffers(int sz);