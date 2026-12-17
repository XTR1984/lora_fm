## Play and Listen FM via Lora (sx127x) transceiver 

## Прослушивание и вещание в модуляции FM через Lora-трансивер (sx1276/sx1278) по Serial-порту или TCP (Wi-Fi).

Зависимости: pyserial

### Использование:



Подправить `pins.h` и `platformio.ini` для своей платы, собрать и залить прошивку.
Использовать `lorafm.py` для приема и передачи.

#### Serial (USB / UART)

RX:

```
python3 lorafm.py --rx --freq 432800000 --output test.bin

python3 lorafm.py --rx --duration=0 --rate=16000 --freq 432800000 | aplay --rate=16000 --channel=1 --format=U8

python3 lorafm.py --rx --duration=0 --rate=16000 --freq 432800000 | sox -t raw -c1 -b8 -r 16000 -e unsigned-integer - record.wav
```


TX:

```
python3 lorafm.py --tx  --freq 432720000 --input test2.bin

sox count.wav -t raw -b8 -e signed-integer -c 1 -r 8000 - |  python3 lorafm.py --tx  --freq 432720000 
```

#### TCP (Wi-Fi)

Прошивка поднимает TCP-сервер на порту **1234** (см. `tcpPort` в `src/main.cpp`).
Чтобы включить Wi-Fi, в `src/config.h` должно быть `#define WIFI_ENABLED`
(и закомментирован `BT_ENABLED`). SSID задаётся в `src/main.cpp` (`ssid`),
пароль — в `src/password.h` (`WIFI_PASSWORD`), либо дефолтный `"12345"`.

После подключения к Wi-Fi в лог Serial печатается IP-адрес устройства:

```
WiFi connected
IP address: 192.168.1.42
```

Далее клиент запускается с `--host <ip>` (и при необходимости `--tcp-port`, по умолчанию 1234):

RX:

```
python3 lorafm.py --host 192.168.1.42 --rx --freq 432800000 --output test.bin

python3 lorafm.py --host 192.168.1.42 --rx --duration=0 --rate=16000 --freq 432800000 | aplay --rate=16000 --channel=1 --format=U8
```

TX:

```
python3 lorafm.py --host 192.168.1.42 --tx --freq 432720000 --input test2.bin

sox count.wav -t raw -b8 -e signed-integer -c 1 -r 8000 - | python3 lorafm.py --host 192.168.1.42 --tx --freq 432720000
```

Несущая (carrier) и замер RSSI:

```
python3 lorafm.py --host 192.168.1.42 --carrier --freq 432800000

python3 lorafm.py --host 192.168.1.42 --getrssi --freq 432800000
```

Примечания по TCP:
- Протокол поверх TCP тот же, что и поверх Serial (COBS-пакеты с CRC16), поэтому
  `--host` и `--port` взаимозаменяемы: меняется только транспорт.
- Устройство обслуживает **одного активного клиента** за раз: канал, первым
  захвативший радио, получает аудио/команды, остальные получают `Busy`.
- TCP-соединение не требует `--baud`; параметр `--port`/`--baud` используется
  только для Serial.



Примечания. 
1. Качественного rx нет, но речь разборчива.  Расстояние приёма изучается.






