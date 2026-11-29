#include "serial_comm.h"
#include  <Arduino.h>
#include "common.h"
#include "radio.h"


bool serial_readByteWithTimeout(uint8_t* byte, unsigned long timeoutMs) {
  unsigned long startTime = millis();
  while (millis() - startTime < timeoutMs) {
    if (Serial.available() > 0) {
      *byte = Serial.read();
      return true;
    }
    delay(1);  
  }
  
  return false; 
}

bool serial_readDataSize(uint16_t* dataSize, unsigned long timeoutMs) {
  uint8_t lowByte, highByte;
  if (!serial_readByteWithTimeout(&lowByte, timeoutMs)) {
    return false;
  }
  if (!serial_readByteWithTimeout(&highByte, timeoutMs)) {
    return false;
  }
  *dataSize = lowByte | (highByte << 8);
  return true;
}


bool fill_txbuffer(uint8_t *buffer, int size){
  int n = 0;
  uint8_t *curpos = buffer;
  int wc = 0;
  while(n<size){
    int readed = Serial.read(curpos, size-n);
    if (readed==-1) {
      wc+=1;
      delay(10);
    }
    else wc=0;
    if (wc>20) {
       return false;
    }
    n+=readed;
    curpos+=readed;
    /*if (readed!=0 ){
      Serial.print(readed);
      Serial.print('/');
      Serial.println(n);
    }*/
    delay(1);
  } 
  return true;
}


void serial_commandprocessor(){
  String str = Serial.readStringUntil('\n');
  if(str.startsWith("init")){
    radio_init();
    if (radio_get_version() !=0x12)
    {
      Serial.println("fail read version");
    }
    else {  
      int freq1 = getValue(str,':',1).toInt();          
      radio_set_freq(freq1);
      rate = getValue(str,':',2).toInt();          
      int bitrate = getValue(str,':',3).toInt();          
      radio_set_bitrate(bitrate);
      Serial.println("ok");
      digitalWrite(LED, HIGH);  
    }
    //Serial.print(str);
    bindex = 0;
  }  
  if(str.startsWith("setfreq")){
    int freq1 = getValue(str,':',1).toInt();          
    radio_set_freq(freq1);
    Serial.print("ok\r\n");
  }  

  if (str.startsWith("read")){
     radio_rxmode();
     mode=MODE_RX; 
     timerstart();
  }
  if (str.startsWith("write")){
      //SX127x_standby();      
      int pwr = getValue(str,':',1).toInt();          
      radio_set_power(pwr);
      Serial.println("ready");
      Serial.flush();
      uint16_t dataSize;
      bool res = serial_readDataSize(&dataSize, 3000);
      if (dataSize == 0 || dataSize > BUFFERSIZE || !res) {
        totalstop();
        blink(2);
      }      
      cur_size = dataSize;
      bool good = false;
      good = fill_txbuffer(airbuffer, dataSize);
      if (!good){
        totalstop();
        blink(3);
      }
      if (good ){
        radio_txmode();
        mode=MODE_TX; 
        timerstart();
      }  
   }
  if (str.startsWith("carrier")){
//      SX127x_standby();        
//      SX127x_set_frequency(&freq); 
      int pwr = getValue(str,':',1).toInt();          
      radio_set_power(pwr);
      radio_txmode();
      delay(5000);
      radio_reset();
    }
  if(str.startsWith("stop")){
    totalstop();
    led_state =false;
    digitalWrite(LED,led_state);
    Serial.flush();
  }

}







void serial_loop() {
      if (Serial.available() > 5) {
    if(mode!=MODE_TX) {
      serial_commandprocessor();  
      led_state =!led_state;
      digitalWrite(LED,led_state);
    }
  }  
  delay(10);
  if (mode==MODE_RX){
      if(radio_wait_ready()) {
        led_state =!led_state;
        digitalWrite(LED,led_state);
        radio_swap_buffers(BUFFERSIZE);
        //Serial.print((char)pcm);
        Serial.write(prevbuffer, BUFFERSIZE);
        Serial.flush();
      }  
  }  
  if (mode==MODE_TX){
    //counter++;
    delay(50);
    //Serial.print("ready ");
    //Serial.print(42);
    //Serial.print("\r\n"); #buggy!
    Serial.println("ready");//
    Serial.flush();
    uint16_t dataSize;
    bool res = serial_readDataSize(&dataSize, 1000);
    if (dataSize == 0 || dataSize > BUFFERSIZE || !res) {
        totalstop();
        //blink(4);
        //delay(1000);
        //if (dataSize==0) blink(2);
        //if (dataSize>BUFFERSIZE) blink(3);
        //if (!res) blink(4);
    }
    else {      
      txsize = dataSize;
      bool good = fill_txbuffer(prevbuffer, txsize);
      if (!good){
        totalstop();
        blink(5);
      }
    }
    //delay(1000);
    radio_wait_ready();
    radio_swap_buffers(txsize);
    //xQueueReceive(interruptQueue, &msg, pdMS_TO_TICKS(1000));  
  } 
}