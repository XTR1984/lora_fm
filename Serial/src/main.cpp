#include <Arduino.h>
#include <SX127x.h>
#include "SX127x_register.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#include "pins.h"

QueueHandle_t interruptQueue;
#define VERSION "1.0.2"

//#define FREQUENCY 452925000
#define DEFAULTFREQUENCY 432800000
#define DEFAULTRATE 8000


uint64_t freq=DEFAULTFREQUENCY;
int      rate = DEFAULTRATE;

#define BUFFERSIZE 8000
#define MODE_OFF 0
#define MODE_RX 1
#define MODE_TX 2

bool led_state = true;
int mode = MODE_OFF;
int txsize = 0;
int cur_txsize = 0;
hw_timer_t *timer = NULL;


uint8_t buffer1[BUFFERSIZE];
uint8_t buffer2[BUFFERSIZE];
uint8_t *curbuffer = buffer1;
uint8_t *prevbuffer = buffer2;
char pcm1,pcm2;
int bindex=0;
int counter=0;



void timerstop(){
  timerStop(timer);
  timerEnd(timer);
}

void totalstop(){
  mode=MODE_OFF;
  timerstop();
  SX127x_reset();
  bindex=0;
  curbuffer = buffer1;    
  led_state =false;
  digitalWrite(LED,led_state);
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

void ARDUINO_ISR_ATTR onTimer(){
  //led_state = !led_state;
  //digitalWrite(LED,HIGH);

  if (mode==MODE_RX){
    pcm1 = SX127x_read_reg(REG_FEI_MSB);
    pcm2 =  SX127x_read_reg(REG_FEI_LSB) ; 
    //uint16_t pcm = pcm1<<8 + pcm2;
    curbuffer[bindex++] = pcm2 + 127;    //8bit sampling
  }  
  if (mode==MODE_TX){
    pcm2 = curbuffer[bindex++]-127;
    SX127x_write_reg(REG_FDEV_LSB, pcm2);
    if (bindex>cur_txsize+5){
       totalstop();
    }
  }
  if (bindex==BUFFERSIZE ){
    bindex = 0;
    char msg = 1;
    uint8_t *tbuf = curbuffer;
    curbuffer = prevbuffer;
    prevbuffer = tbuf;   
    cur_txsize = txsize;
    xQueueSendFromISR(interruptQueue, &msg, NULL);
  }

}



void timerstart(){
  // Set timer frequency 
  int tfreq = 1440000;
  timer = timerBegin(tfreq);
  // Attach onTimer function to our timer.
  timerAttachInterrupt(timer, &onTimer);
  // Set alarm to call onTimer function every 125 microseconds.
  // Repeat the alarm (third parameter) with unlimited count = 0 (fourth parameter).
  timerAlarm(timer, tfreq/rate, true, 0);   
  led_state =true;
  digitalWrite(LED,led_state);
}


void setup() {
  //setCpuFrequencyMhz(240);
  pinMode(LED,OUTPUT);
  digitalWrite(LED, LOW);  
  Serial.begin(230400); //921600
  //#Serial.setPins(RX,TX, CTS, RTS_PIN)
  Serial.println("lora fm  fw " VERSION);
  //Serial.setTxTimeoutMs()
  Serial.setRxBufferSize(8000);
  //Serial.setTimeout(5000);
  delay(1000);
  interruptQueue = xQueueCreate( 100, 1 );
  SX127x_begin();
  delay(100);
  SX127x_standby();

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



bool readByteWithTimeout(uint8_t* byte, unsigned long timeoutMs) {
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

bool readDataSize(uint16_t* dataSize, unsigned long timeoutMs) {
  uint8_t lowByte, highByte;
  if (!readByteWithTimeout(&lowByte, timeoutMs)) {
    return false;
  }
  if (!readByteWithTimeout(&highByte, timeoutMs)) {
    return false;
  }
  *dataSize = lowByte | (highByte << 8);
  return true;
}


void serial_commandprocessor(){
  String str = Serial.readStringUntil('\n');
  if(str.startsWith("init")){
    SX127x_begin();
    char vers = SX127x_read_reg(0x42);
    if (vers!=0x12)
    {
      Serial.println("fail read version");
    }
    else {  
      int freq1 = getValue(str,':',1).toInt();          
      freq = (uint64_t) freq1;
      SX127x_set_frequency(&freq);       
      rate = getValue(str,':',2).toInt();          
      int bitrate = getValue(str,':',3).toInt();          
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
      Serial.println("ok");
      digitalWrite(LED, HIGH);  
    }
    //Serial.print(str);
    bindex = 0;
  }  
  if(str.startsWith("setfreq")){
    SX127x_standby();
    int freq1 = getValue(str,':',1).toInt();          
    freq = (uint64_t) freq1;
    SX127x_set_frequency(&freq);       
    Serial.print("ok\r\n");
  }  

  if (str.startsWith("read")){
     SX127x_standby();      
     SX127x_write_reg(REG_DETECT_OPTIMIZE, 0x00);   // continuous MODE
     SX127x_write_reg(REG_OP_MODE, 0x05);   //rx MODE
     mode=MODE_RX; 
     timerstart();
  }
  if (str.startsWith("write")){
      SX127x_standby();      
      int pwr = getValue(str,':',1).toInt();          
      if(pwr <= 15) SX127x_set_TX_power(pwr, false); // For PWR between 2-15: Do not use the +20dBm option on PA_BOOT
      else SX127x_set_TX_power(pwr, true); // For PWR between 5-20: Enable the +20dBm option on PA_BOOT
      
      //Serial.print("ready ");
      //counter = 0;
      //Serial.print(counter);
      //Serial.print("\r\n");
      Serial.println("ready");
      Serial.flush();
      uint16_t dataSize;
      bool res = readDataSize(&dataSize, 3000);
      if (dataSize == 0 || dataSize > BUFFERSIZE || !res) {
        totalstop();
        blink(2);
      }      
      cur_txsize = dataSize;
      bool good = false;
      good = fill_txbuffer(curbuffer, dataSize);
      if (!good){
        totalstop();
        blink(3);
      }
      if (good ){
        SX127x_write_reg(REG_DETECT_OPTIMIZE, 0x00);   // continuous MODE
        SX127x_write_reg(REG_OP_MODE, 0x0B);   //tx MODE
        mode=MODE_TX; 
        timerstart();
      }  
   }
  if (str.startsWith("carrier")){
      SX127x_standby();        
      SX127x_set_frequency(&freq); 
      int pwr = getValue(str,':',1).toInt();          
      if(pwr <= 15) SX127x_set_TX_power(pwr, false); // For PWR between 2-15: Do not use the +20dBm option on PA_BOOT
      else SX127x_set_TX_power(pwr, true); // For PWR between 5-20: Enable the +20dBm option on PA_BOOT
      SX127x_write_reg(REG_DETECT_OPTIMIZE, 0x00);   // continuous MODE
      SX127x_write_reg(REG_OP_MODE, 0x0B);   //tx MODE
      delay(5000);
      SX127x_reset();
    }
  if(str.startsWith("stop")){
    totalstop();
    led_state =false;
    digitalWrite(LED,led_state);
    Serial.flush();
  }

}

void loop() {
  if (Serial.available() > 5) {
    if(mode!=MODE_TX) {
      serial_commandprocessor();  
      led_state =!led_state;
      digitalWrite(LED,led_state);
    }
  }  
  delay(10);
  if (mode==MODE_RX){
      char msg;
      if(xQueueReceive(interruptQueue, &msg, portMAX_DELAY)) {
        led_state =!led_state;
        digitalWrite(LED,led_state);
        //Serial.print((char)pcm);
        Serial.write(prevbuffer, BUFFERSIZE);
        Serial.flush();
      }  
  }  
  if (mode==MODE_TX){
    char msg;
    counter++;
    delay(50);
    //Serial.print("ready ");
    //Serial.print(42);
    //Serial.print("\r\n"); #buggy!
    Serial.println("ready");//
    Serial.flush();
    uint16_t dataSize;
    bool res = readDataSize(&dataSize, 1000);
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
    xQueueReceive(interruptQueue, &msg, pdMS_TO_TICKS(1000));  
  }  
}


