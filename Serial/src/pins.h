#ifndef __PINS__H__
#define __PINS__H__

#ifdef ARDUINO_LOLIN_S2_MINI
#define SX127x_SCK   36
#define SX127x_MISO  37
#define SX127x_MOSI  35
#define SX127x_SS  34
#define SX127x_RESET 39
#define SX127x_DIO0 33
#define LED 15

#define UART_RX 18
#define UART_TX 17
#define SDA 8
#define SCL 9
#endif

#ifdef LILYGO  //t3_v1.6.1
#define SX127x_RESET 23
#define SX127x_SCK   5
#define SX127x_MISO  19
#define SX127x_MOSI  27
#define SX127x_SS  18
#define SX127x_DIO0 26
#define LED 25
#endif


#ifdef C2lora868
#define SX127x_RESET 4
#define SX127x_SCK   7
#define SX127x_MISO  18
#define SX127x_MOSI  10
#define SX127x_SS  3
#define SX127x_DIO0 5
#define LED 6
#define UART_RX 19
#define UART_TX 20

#endif


#endif