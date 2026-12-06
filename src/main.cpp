#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#define TAG "main"
#include <WiFi.h>

#include "radio.h"
#include "tcp_transport.h"
#include "app.h"

#define RADIOLOOPREPORT
#define QUEUEPCMREPORT
#define TCPREPORT

#if __has_include("password.h")
  #include "password.h"
#endif
#ifndef WIFI_PASSWORD
    #define WIFI_PASSWORD "12345"
#endif

const char* ssid = "X";
const char* password = WIFI_PASSWORD;
const int tcpPort = 1234;




#define VERSION "1.2.0"


//SerialTransport  serial(Serial);
TcpTransport     tcp(1234);
//BtSppTransport   bt;
AppState         state;
RadioDriver      radio(state);
App              app(radio, state);


void setup() {
  //setCpuFrequencyMhz(240);
  pinMode(LED,OUTPUT);
  digitalWrite(LED, LOW);  
  Serial.setRxBufferSize(8000);
  Serial.setDebugOutput(true);
  Serial.begin(115200); //230400 921600
  //#Serial.setPins(RX,TX, CTS, RTS_PIN)
  Serial.println("lora fm  fw " VERSION);
 // esp_log_level_set("*", ESP_LOG_DEBUG);
  //Serial.setTxTimeoutMs()
  //Serial.setTimeout(5000);
  delay(1000);
  radio.init();
  radio.start();

  #define WIFI_STATIC_TX_BUFFER_NUM 64
  // Инициализация Wi-Fi
  WiFi.useStaticBuffers(true);
  WiFi.setSleep(false);
  WiFi.begin(ssid, password);
  
  WiFi.setTxPower(WIFI_POWER_7dBm);
  
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("");
  Serial.println("WiFi connected");
  Serial.println("IP address: ");
  Serial.println(WiFi.localIP());
  Serial.print("RSSI Wi-Fi: ");
  Serial.print(WiFi.RSSI());       
  Serial.println(" dBm");
  Serial.printf("WiFi sleep: %s\n", WiFi.getSleep() ? "ON" : "OFF");


  if(WiFi.isConnected()){
     tcp.begin();
     app.addTransport(&tcp);
  }


app.start();

}

void loop() {
   
}


