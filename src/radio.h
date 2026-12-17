#pragma once
#include <stdint.h>
#include <stddef.h>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include "driver/timer.h"
#include "app_state.h"

// SX127x register helpers 
#include <SX127x.h>
#include "SX127x_register.h"
#include "pins.h"

enum : uint8_t { MODE_READY = 0, MODE_TX = 1, MODE_RX = 2 };

class RadioDriver {
public:
    explicit RadioDriver(AppState& state);
    ~RadioDriver();

    // ---- lifecycle ----
    bool start();
    void stop();

    // ---- radio control ----
    void init();
    void standby();
    char getVersion();
    void setFreq(int freqHz);
    void setBitrate(int bps);
    void setPower(int dbm);
    void reset();

    // ---- stream control ----
    void beginRx(int rate);
    void beginTx(int rate);
    void beginCarrier();
    void endStream();

    // other
    // One-shot RSSI measurement at freqHz: ends any active stream
    // (timer/ISR/LED), tunes, samples RSSI and returns radio to standby.
    int16_t getRSSI(uint32_t freqHz);

    // ---- data path ----
    bool queuePcm(const uint8_t* p, uint16_t n, unsigned long timeoutMs = 2000);

    // ---- RX audio callback ----
    using AudioCb = void (*)(void* ctx, const uint8_t* pcm, uint16_t len);
    void setAudioCallback(AudioCb cb, void* ctx) { audioCb = cb; audioCtx = ctx; }

private:
    AppState& state;
    static RadioDriver* instance_;
    // Radio state
    uint64_t freq = 433800000ULL;
    static constexpr size_t RADIO_SLOT_SIZE = 800;   // 1600 - 200 ms @ 8 kHz  x8 = 1.6 s total buffer
    static constexpr size_t RADIO_SLOTS     = 8;      // 

    uint8_t  slots[RADIO_SLOTS][RADIO_SLOT_SIZE];
    size_t   slotLen[RADIO_SLOTS];     // actual bytes per slot
    volatile uint8_t writeIdx = 0;
    volatile uint8_t readIdx  = 0;
    volatile uint8_t count    = 0;     // filled slots (0..RADIO_SLOTS)    

    //sync
    std::mutex              mtx;
    SemaphoreHandle_t isrSem   = nullptr;   // slot done (RX) / ring empty (TX)
    portMUX_TYPE      ringMux  = portMUX_INITIALIZER_UNLOCKED;
    std::condition_variable cv;

    // ---- current slot (read by ISR) ----
    volatile uint8_t* airbuffer = nullptr;
    volatile uint8_t* filled = nullptr;
    volatile uint16_t bindex    = 0;
    volatile uint16_t curSize   = 0;
    volatile uint8_t  mode      = MODE_READY;
    volatile uint32_t isrTicks = 0;
    volatile uint32_t txSlots;
    volatile uint32_t rxSlots;

    // Thread
    TaskHandle_t radioTaskHandle = nullptr;
    bool     running{false};

    // Timer
    hw_timer_t* timer     = nullptr;
    int         timerRate = 0;

    // RX audio callback
    AudioCb audioCb  = nullptr;
    void*   audioCtx = nullptr;

    // Internals
    void radioLoop();
    static void radioEntry(void* arg);
    static void  timerTrampoline();
    void fmTimerHandler();
    void startTimer(int rate);
    void stopTimer();
};