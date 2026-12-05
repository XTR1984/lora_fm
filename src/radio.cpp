#include "radio.h"
#include <string.h>
#include <freertos/stream_buffer.h>
#include <Arduino.h>


// ---------- ctor / dtor ----------

RadioDriver* RadioDriver::instance_ = nullptr;


RadioDriver::RadioDriver(AppState& state) : state(state) {
    instance_ = this;
}

RadioDriver::~RadioDriver() {
    stop();
}

// ---------- lifecycle ----------

bool RadioDriver::start() {
    running = true;
    xTaskCreatePinnedToCore(
        radioEntry,
        "radio_loop",
        8192,           // Стек в байтах
        this,           // Параметр (this)
        10,             // Приоритет (выше loopTask, ниже Wi-Fi)
        &radioTaskHandle,
        1               // Ядро 1 (APP_CPU), Wi-Fi обычно на ядре 0
    );
    return true;
}

void RadioDriver::stop() {
    running = false;
    stopTimer();
    vTaskDelete(radioTaskHandle);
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
    stopTimer();
    SX127x_standby();
    SX127x_write_reg(REG_DETECT_OPTIMIZE, 0x00);
    SX127x_write_reg(REG_OP_MODE, 0x05);        // RX continuous

    airbuffer = bufA;
    bindex    = 0;
    curSize   = RADIO_BUF_SIZE;
    mode      = MODE_RX;

    startTimer(rate);
    state.rx_active = true;
    state.tx_active = false;
}

void RadioDriver::beginTx(int rate) {
    stopTimer();
    SX127x_write_reg(REG_DETECT_OPTIMIZE, 0x00);
    SX127x_write_reg(REG_OP_MODE, 0x0B);        // TX

    mode = MODE_TX;
    startTimer(rate);

    state.tx_active = true;
    state.rx_active = false;
    state.txBytes   = 0;
}

void RadioDriver::beginCarrier(){
    stopTimer();
    standby();
    setFreq(state.freq);
    delay(1);
    SX127x_write_reg(REG_DETECT_OPTIMIZE, 0x00);
    SX127x_write_reg(REG_OP_MODE, 0x0B);        // TX

  
}

void RadioDriver::endStream() {
    stopTimer();
    SX127x_standby();
    SX127x_disable();

    state.tx_active = false;
    state.rx_active = false;
}

// ---------- data path ----------

bool RadioDriver::queuePcm(const uint8_t* p, uint16_t n, unsigned long timeoutMs) {
    std::unique_lock<std::mutex> lk(mtx);
    // wait for space in fill
    if (!cv.wait_for(lk, std::chrono::milliseconds(timeoutMs),
                     [&]{ return fillLen + n <= RADIO_BUF_SIZE || fillLen == 0; })) {
        return false;
    }
    memcpy(fill + fillLen, p, n);
    fillLen += n;

    static uint32_t qBytes = 0;
    static uint32_t qLast = 0;
    
    qBytes += n;
    uint32_t now = millis();
    if (now - qLast >= 1000) {
        Serial.printf("%u: queuePcm: %u B/s, fillLen=%u\n", now, qBytes, fillLen);
        qBytes = 0;
        qLast = now;
    }
    
    
    cv.notify_one();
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

void RadioDriver::fmTimerHandler() {
    char pcm1, pcm2;
    isrTicks++;
    if (mode == MODE_RX) {
        pcm1 = SX127x_read_reg(REG_FEI_MSB);
        pcm2 = SX127x_read_reg(REG_FEI_LSB);
        airbuffer[bindex++] = (uint8_t)(pcm2 + 127);
    } else if (mode == MODE_TX) {
        pcm2 = (char)(airbuffer[bindex++] - 127);
        SX127x_write_reg(REG_FDEV_LSB, (uint8_t)pcm2);
    }

    if (bindex > curSize) {
        bindex = 0;
        mode   = MODE_READY;
        isrBuffersDone++;
        char msg = 1;
        state.ledToggle();
        BaseType_t woken = pdFALSE;
        xSemaphoreGiveFromISR(isrSem, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

// ---------- radio loop ----------

void RadioDriver::radioLoop() {
    char msg;
    uint32_t swaps = 0;
    uint32_t lastReport = millis();
    uint32_t isrLast = 0;    
    uint32_t lastTicks = 0;    
    while (running) {
        if (state.carrierOn &&
            (int32_t)(millis() - state.carrierDeadline) >= 0) {
            SX127x_standby();
            state.carrierOn = false;
            state.tx_active = false;
            state.ledOff();
        }

        bool haveFullBuffer = false;
        {
            std::unique_lock<std::mutex> lk(mtx);
            haveFullBuffer = (fillLen >= RADIO_BUF_SIZE);
        }

        bool bufferDone;
        if (state.tx_active && mode == MODE_READY && haveFullBuffer) {
            bufferDone = true;    // first buffer, no semaphore needed
        } else {
            bufferDone = (xSemaphoreTake(isrSem, pdMS_TO_TICKS(10)) == pdTRUE);
        }

        if (state.tx_active && mode == MODE_READY && bufferDone) {
            uint8_t* buf = nullptr;
            size_t   len = 0;
            {
                std::unique_lock<std::mutex> lk(mtx);
                if (fillLen >= RADIO_BUF_SIZE) {   // full buffer ready
                    std::swap(fill, air);
                    buf = air;
                    len = fillLen;
                    fillLen = 0;
                    swaps++;
                  }
                cv.notify_one();
            }
            if (buf) { airbuffer = buf; bindex = 0; curSize = len; mode = MODE_TX; }
        }

        uint32_t now = millis();
        if (now - lastReport >= 1000) {
            uint32_t isrNow = isrBuffersDone;   // volatile counter from ISR
            Serial.printf("%u: radioLoop: swaps/s=%u, isrBuf/s=%u, mode=%u, fillLen=%u ISR ticks/s: %u\n",
                          now,
                          swaps,
                          isrNow - isrLast,
                          mode,
                          fillLen,
                          isrTicks - lastTicks);
            swaps     = 0;
            isrLast   = isrNow;
            lastTicks = isrTicks;
            lastReport = now;                   // <-- update window
        }      
        // else if (state.rx_active && mode == MODE_READY && timerDone) {
        //     if (audioCb) audioCb(audioCtx, (const uint8_t*)airbuffer, curSize);

        //     uint8_t* next = (airbuffer == bufA) ? bufB : bufA;
        //     airbuffer = next;
        //     bindex    = 0;
        //     curSize   = RADIO_BUF_SIZE;
        //     mode      = MODE_RX;
        // }
        //vTaskDelay(1 / portTICK_PERIOD_MS);
    }
}