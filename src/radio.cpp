#include "radio.h"
#include "debug.h"
#include <string.h>
#include <freertos/stream_buffer.h>
#include <Arduino.h>


// ---------- ctor / dtor ----------

RadioDriver* RadioDriver::instance_ = nullptr;


RadioDriver::RadioDriver(AppState& state) : state(state) {
    instance_ = this;
    airbuffer = slots[0];
    for (size_t i = 0; i < RADIO_SLOTS; i++) slotLen[i] = 0;
}

RadioDriver::~RadioDriver() {
    stop();
}

// ---------- lifecycle ----------

bool RadioDriver::start() {
    running = true;
    isrSem   = xSemaphoreCreateBinary();
    xTaskCreatePinnedToCore(
        radioEntry,
        "radio_loop",
        4096,           // Стек в байтах
        this,           // Параметр (this)
        10,             // Приоритет (выше loopTask, ниже Wi-Fi)
        &radioTaskHandle,
        1               // Ядро 1 (APP_CPU), Wi-Fi обычно на ядре 0
    );
    return true;
}


void RadioDriver::stop() {
    running = false;
//    stopTimer();
//    if (radioTaskHandle) { vTaskDelay(pdMS_TO_TICKS(50)); vTaskDelete(radioTaskHandle); radioTaskHandle = nullptr; }
//    if (isrSem)   { vSemaphoreDelete(isrSem);   isrSem   = nullptr; }
}

void RadioDriver::radioEntry(void* arg) {
    static_cast<RadioDriver*>(arg)->radioLoop();
    vTaskDelete(nullptr);
}

// ---------- radio control ----------

void RadioDriver::init() {
    isrSem = xSemaphoreCreateBinary();
    SX127x_begin();
    delay(100);
    SX127x_standby();
}

void RadioDriver::standby(){
    SX127x_standby();
}

char RadioDriver::getVersion() {
    return SX127x_read_reg(0x42);
}

void RadioDriver::setFreq(int freqHz) {
    freq = (uint64_t)freqHz;
    SX127x_set_frequency(&freq);
}

void RadioDriver::setBitrate(int bitrate) {
    int bitratevalue = 32000000 / bitrate;
    uint8_t br_lsb = bitratevalue & 0xFF;
    uint8_t br_msb = (bitratevalue >> 8) & 0xFF;
    SX127x_write_reg(REG_BITRATE_MSB, br_msb);
    SX127x_write_reg(REG_BITRATE_LSB, br_lsb);
}

void RadioDriver::setPower(int pwr) {
    if (pwr <= 15) SX127x_set_TX_power(pwr, false);
    else           SX127x_set_TX_power(pwr, true);
}

void RadioDriver::reset() {
    SX127x_reset();
}

// ---------- stream control ----------

void RadioDriver::beginRx(int rate) {
    endStream();
    setFreq(state.freq);
    delay(1);
    SX127x_write_reg(REG_DETECT_OPTIMIZE, 0x00);
    SX127x_write_reg(REG_OP_MODE, 0x05);   // RX continuous


    portENTER_CRITICAL(&ringMux);
    writeIdx = 0;
    readIdx  = 0;
    count    = 0;
    for (size_t i = 0; i < RADIO_SLOTS; i++) slotLen[i] = 0;
    portEXIT_CRITICAL(&ringMux);


    airbuffer = slots[0];
    bindex    = 0;
    curSize   = RADIO_SLOT_SIZE;
    mode      = MODE_RX;

    startTimer(rate);
    state.rx_active = true;
    state.tx_active = false;
}

void RadioDriver::beginTx(int rate) {
    endStream();
    setFreq(state.freq);

    SX127x_write_reg(REG_DETECT_OPTIMIZE, 0x00);
    SX127x_write_reg(REG_OP_MODE, 0x0B);   // TX
    delay(50);

    portENTER_CRITICAL(&ringMux);
    writeIdx = 0;
    readIdx  = 0;
    count    = 0;
    for (size_t i = 0; i < RADIO_SLOTS; i++) slotLen[i] = 0;
    portEXIT_CRITICAL(&ringMux);


    mode = MODE_READY;   // ISR will start when first slot is committed
    startTimer(rate);
    state.tx_active = true;
    state.rx_active = false;



}

void RadioDriver::endStream() {
    stopTimer();
    SX127x_standby();
    //SX127x_disable();
    state.tx_active = false;
    state.rx_active = false;
    state.ledOff();              // LED was turned on by startTimer()
    mode = MODE_READY;
}

void RadioDriver::beginCarrier(){
    stopTimer();
    standby();
    setFreq(state.freq);
    delay(1);
    SX127x_write_reg(REG_DETECT_OPTIMIZE, 0x00);
    SX127x_write_reg(REG_OP_MODE, 0x0B);        // TX

  
}


// ---------- data path ----------

bool RadioDriver::queuePcm(const uint8_t* p, uint16_t n, unsigned long timeoutMs) {
    if (n == 0) return true;
    if (n > RADIO_SLOT_SIZE) return false;
    unsigned long start = millis();
    //wait for a free slot (backpressure)
    while (true) {
        portENTER_CRITICAL(&ringMux);
        bool canWrite = (slotLen[writeIdx] + n <= RADIO_SLOT_SIZE) &&
                        (slotLen[writeIdx] > 0 || count < RADIO_SLOTS - 1);
        portEXIT_CRITICAL(&ringMux);
        if (canWrite) break;
        if (millis() - start >= timeoutMs) return false;
         vTaskDelay(1 / portTICK_PERIOD_MS);
    }

    // 2. Copy data (no critical section: ISR reads other slots)
    memcpy(slots[writeIdx] + slotLen[writeIdx], p, n);
    slotLen[writeIdx] += n;

    // 3. Commit if full
    if (slotLen[writeIdx] >= RADIO_SLOT_SIZE) {
        portENTER_CRITICAL(&ringMux);
        uint8_t next = (writeIdx + 1) % RADIO_SLOTS;
        slotLen[next] = 0;
        writeIdx = next;
        count = count + 1;
        portEXIT_CRITICAL(&ringMux);

    }

    #ifdef QUEUEPCMREPORT
        static uint32_t qBytes = 0;
        static uint32_t qLast = 0;
        
        qBytes += n;
        uint32_t now = millis();
        if (now - qLast >= 1000) {
            Serial.printf("%u: queuePcm: %u B/s, count=%u,  slotLen=%u\n", now, qBytes, count,  slotLen[writeIdx]);
            qBytes = 0;
            qLast = now;
        }    
    #endif
    
    if (state.tx_active && mode == MODE_READY && count>0) {
        // TX idle: start playing now
        xSemaphoreGive(isrSem);   // wake radioLoop
        
    }
    return true;
}
// ---------- timer ----------

void IRAM_ATTR RadioDriver::timerTrampoline() {
    if (instance_) instance_->fmTimerHandler();
}

void RadioDriver::startTimer(int rate) {
    if (timerRate == rate && timer != nullptr) return;
    if (timer) stopTimer();

    int tfreq = 1440000;
    timer = timerBegin(tfreq);
    timerAttachInterrupt(timer, &RadioDriver::timerTrampoline);
    timerAlarm(timer, tfreq / rate, true, 0);

    state.ledOn();
    timerRate = rate;
}

void RadioDriver::stopTimer() {
    if (!timer) return;
    timerStop(timer);
    timerDetachInterrupt(timer);
    timerEnd(timer);
    timer     = nullptr;
    timerRate = 0;
}

// ---------- ISR ----------

void IRAM_ATTR RadioDriver::fmTimerHandler() {
    isrTicks = isrTicks + 1;
    if (mode == MODE_TX) {
        int8_t pcm = (int8_t)(airbuffer[bindex]);
        SX127x_write_reg(REG_FDEV_LSB, (uint8_t)pcm);
        bindex = bindex + 1;

        if (bindex >= curSize) {
            bindex = 0;
            bool got = false;
            uint8_t* next = nullptr;
            uint16_t len  = 0;
            txSlots=  txSlots + 1;

            portENTER_CRITICAL_ISR(&ringMux);
            if (count > 0) {
                next    = slots[readIdx];
                len     = slotLen[readIdx];
                readIdx = (readIdx + 1) % RADIO_SLOTS;
                count = count - 1;
                got = true;
            }
            portEXIT_CRITICAL_ISR(&ringMux);

            if (got) {
                airbuffer = next;
                curSize   = len;

            } else {
                // ring empty — TX idle, tell radioLoop
                mode = MODE_READY;
                BaseType_t woken = pdFALSE;
                xSemaphoreGiveFromISR(isrSem, &woken);
                portYIELD_FROM_ISR(woken);
            }
        }
        return;
    }

    if (mode == MODE_RX) {
        uint8_t pcm1 = SX127x_read_reg(REG_FEI_MSB);
        uint8_t pcm2 = SX127x_read_reg(REG_FEI_LSB);
        airbuffer[bindex] = pcm2 +128;
        bindex = bindex + 1;

        if (bindex >= curSize) {
            rxSlots = rxSlots+1;
            bindex = 0;
            mode = MODE_READY;
            BaseType_t woken = pdFALSE;
            xSemaphoreGiveFromISR(isrSem, &woken);
            portYIELD_FROM_ISR(woken);
        }

        //todo DIO2 variant

        return;
    }
}

// ---------- radio loop ----------

void RadioDriver::radioLoop() {
    uint32_t lastReport = millis();
    int     rxSlotsLast, txSlotsLast; 
    uint32_t lastTicks = 0;        
    while (running) {
        // carrier auto-off
        if (state.carrierOn &&
            (int32_t)(millis() - state.carrierDeadline) >= 0) {
            SX127x_standby();
            state.carrierOn = false;
            state.tx_active = false;
            state.ledOff();
        }

        bool done = (xSemaphoreTake(isrSem, pdMS_TO_TICKS(10)) == pdTRUE);

        // ---- RX: ISR filled a slot, ship it, arm next ----
        if (state.rx_active && mode == MODE_READY && done) {
            filled = airbuffer;
            airbuffer = (airbuffer == slots[0]) ? slots[1] : slots[0];
            bindex    = 0;
            curSize   = RADIO_SLOT_SIZE;
            mode      = MODE_RX;
            if (audioCb) audioCb(audioCtx, (const uint8_t*)filled, curSize);
            continue;
        }

        //---- TX: ring empty — try to restart, or stop ----
        if (state.tx_active && mode == MODE_READY && done) {
            bool got = false;
            uint8_t* next = nullptr;
            uint16_t len  = 0;

            portENTER_CRITICAL(&ringMux);
            if (count > 0) {
                next    = slots[readIdx];
                len     = slotLen[readIdx];
                readIdx = (readIdx + 1) % RADIO_SLOTS;
                count =  count - 1;
                got = true;
            }
            portEXIT_CRITICAL(&ringMux);

            if (got) {
                airbuffer = next;
                curSize   = len;
                bindex    = 0;
                mode      = MODE_TX;
                //Serial.printf("mode tx len=%u readIdx=%u count=%u\n ", len, readIdx);
            } else {
                // no data for a while — stop TX
                state.tx_active = false;
                SX127x_standby();
                stopTimer();
                state.ledOff();
            }
        }

        #ifdef RADIOLOOPREPORT
        uint32_t now = millis();
        if (now - lastReport >= 1000) {
            Serial.printf("%u: radioLoop: txSlots/s=%u, rxSlots/s=%u, mode=%u,  count=%u,  ISR ticks/s: %u\n",
                          now,
                          txSlots - txSlotsLast,
                          rxSlots - rxSlotsLast,
                          mode,
                          count,
                          isrTicks - lastTicks);
            lastTicks = isrTicks;
            txSlotsLast = txSlots;
            rxSlotsLast = rxSlots;
            lastReport = now;

        }
        #endif
    }
}

int16_t RadioDriver::getRSSI(uint32_t freqHz) {
    endStream();                 // stop timer/ISR, standby, mode = MODE_READY
    state.carrierOn = false;
    state.ledOff();

    setFreq(freqHz);

    // FSK continuous RX, but WITHOUT the sample timer:
    // just listen a few ms so REG_RSSI_VALUE holds a valid value.
    SX127x_write_reg(REG_DETECT_OPTIMIZE, 0x00);
    SX127x_write_reg(REG_OP_MODE, 0x05);   // RX continuous
    delay(3);

    int16_t rssi = SX127x_getRSSI();       // dBm (negative)
    SX127x_standby();                      // back to standby
    state.ledOff();
    return rssi;
}
