#pragma once
#include <Arduino.h>
#include "pins.h"
#define MODE_OFF 0
#define MODE_RX 1
#define MODE_TX 2
#define MODE_READY 3

#define BUFFERSIZE 4000
#define DEFAULTRATE 8000

extern uint8_t buffer1[BUFFERSIZE];
extern uint8_t buffer2[BUFFERSIZE];



extern int mode;
extern int do_quit;
extern bool led_state;
extern int bindex;
extern uint8_t *airbuffer;
extern uint8_t *prevbuffer;
extern int txsize;
extern int cur_size;
extern hw_timer_t *timer;
extern int      rate;


String getValue(String data, char separator, int index);

void sighandler(void);
void timerstart();
void timerstop();
void totalstop();
void blink(int n);