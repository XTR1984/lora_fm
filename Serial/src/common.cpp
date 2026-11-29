#include "common.h"
#include <Arduino.h>
#include "radio.h"

int mode = MODE_OFF;
int do_quit = 0;

//#define FREQUENCY 452925000

uint8_t buffer1[BUFFERSIZE];
uint8_t buffer2[BUFFERSIZE];


bool led_state = true;

int txsize = 0;
int cur_size = 0;


uint8_t *airbuffer = buffer2;
uint8_t *prevbuffer = buffer1;

int bindex=0;
int counter=0;


hw_timer_t *timer = NULL;

int      rate = DEFAULTRATE;


void timerstart(){
  // Set timer frequency 
  int tfreq = 1440000;
  timer = timerBegin(tfreq);
  timerAttachInterrupt(timer, &fm_timer_handler);
  // Set alarm to call onTimer function every 125 microseconds.
  // Repeat the alarm (third parameter) with unlimited count = 0 (fourth parameter).
  timerAlarm(timer, tfreq/rate, true, 0);   
  led_state =true;
  digitalWrite(LED,led_state);
}




void timerstop(){
  
  timerStop(timer);
  timerEnd(timer);
}




void totalstop(){
  mode=MODE_OFF;
  timerstop();
  radio_stop();
  bindex=0;
  airbuffer = buffer2;    
  prevbuffer = buffer1;
  led_state =false;
  digitalWrite(LED,led_state);
}




String getValue(String data, char separator, int index)  //by Odis Harkins https://arduino.stackexchange.com/a/1237
{
    int found = 0;
    int strIndex[] = { 0, -1 };
    int maxIndex = data.length() - 1;

    for (int i = 0; i <= maxIndex && found <= index; i++) {
        if (data.charAt(i) == separator || i == maxIndex) {
            found++;
            strIndex[0] = strIndex[1] + 1;
            strIndex[1] = (i == maxIndex) ? i+1 : i;
        }
    }
    return found > index ? data.substring(strIndex[0], strIndex[1]) : "";
}


void sighandler(void){
	fprintf(stderr, "stopping!\n");
	do_quit = 1;			
}

void blink(int n){
  digitalWrite(LED,LOW);
  delay(1000);
  for(int i = 0; i< n;i++){
    digitalWrite(LED,HIGH);
    delay(300);
    digitalWrite(LED,LOW);
    delay(300);
  }
  delay(1000);
}


