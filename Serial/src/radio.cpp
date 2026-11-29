#include "radio.h"
#include <SX127x.h>
#include "SX127x_register.h"
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "common.h"

QueueHandle_t interruptQueue;

#define DEFAULTFREQUENCY 432800000
uint64_t freq=DEFAULTFREQUENCY;



void radio_init(){
  interruptQueue = xQueueCreate( 100, 1 );
  SX127x_begin();
  delay(100);
  SX127x_standby();
}


void radio_stop(){
  //SX127x_reset();
  SX127x_disable();
}

void radio_reset(){
   SX127x_reset();
}


void radio_set_freq(int freq1){
//      SX127x_standby();
      freq = (uint64_t) freq1;
      SX127x_set_frequency(&freq);       
}

void radio_set_rate(int rate){

}

char radio_get_version(){
    char vers = SX127x_read_reg(0x42);
    return vers;
}

void radio_rxmode(){
     SX127x_standby();      
     SX127x_write_reg(REG_DETECT_OPTIMIZE, 0x00);   // continuous MODE
     SX127x_write_reg(REG_OP_MODE, 0x05);   //rx MODE
     cur_size = BUFFERSIZE;
     mode = MODE_RX;
     timerstart();
}


void radio_txmode(){
     SX127x_write_reg(REG_DETECT_OPTIMIZE, 0x00);   // continuous MODE
     SX127x_write_reg(REG_OP_MODE, 0x0B);   //tx MODE
     mode = MODE_TX;
     timerstart();
}

void radio_set_power(int pwr){
      if(pwr <= 15) SX127x_set_TX_power(pwr, false); // For PWR between 2-15: Do not use the +20dBm option on PA_BOOT
      else SX127x_set_TX_power(pwr, true); // For PWR between 5-20: Enable the +20dBm option on PA_BOOT
}

void radio_set_bitrate(int bitrate){
      int bitratevalue = 32000000/bitrate;
      uint8_t br_lsb = bitratevalue && 0xFF;
      uint8_t br_msb = (bitratevalue >>8) && 0xFF;
      SX127x_write_reg(REG_BITRATE_MSB, br_msb);
      SX127x_write_reg(REG_BITRATE_LSB, br_lsb);
      //SX127x_write_reg(REG_BITRATE_MSB, 0x2);  // set bitrate from 4.8kb/s to 48кb/s.
      //SX127x_write_reg(REG_BITRATE_LSB, 0x9B);

      //SX127x_write_reg(REG_PLL_HOP, 0xAD);   // freq hop mode 
      
      //fdev = fdev/61;
      //SX127x_write_reg(0x4, fdev>>8);
      //SX127x_write_reg(0x5, fdev&&0xff);


}

int radio_wait_ready(){
  char msg;
  int r = xQueueReceive(interruptQueue, &msg, 2000);
  return r ;
}

void ARDUINO_ISR_ATTR fm_timer_handler(){
  //led_state = !led_state;
  //digitalWrite(LED,HIGH);
  char pcm1,pcm2;
  if (mode==MODE_RX){
    pcm1 = SX127x_read_reg(REG_FEI_MSB);
    pcm2 =  SX127x_read_reg(REG_FEI_LSB) ; 
    //uint16_t pcm = pcm1<<8 + pcm2;
    airbuffer[bindex++] = pcm2 + 127;    //8bit sampling
  }  
  if (mode==MODE_TX){
    pcm2 = airbuffer[bindex++]-127;
    SX127x_write_reg(REG_FDEV_LSB, pcm2);
  }
  if (bindex>=cur_size ){
    bindex = 0;
    char msg = 1;
    mode = MODE_READY;
    xQueueSendFromISR(interruptQueue, &msg, NULL);
  }

}


void radio_swap_buffers(int sz)
{
    uint8_t *tbuf = airbuffer;
    airbuffer = prevbuffer;
    prevbuffer = tbuf;   
    cur_size = sz;
    //Serial.print("txsize="+String(txsize));
}