#pragma once
#include <stdint.h>
#include <stddef.h>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include "driver/timer.h"
#include "app_state.h"

// SX127x register helpers (provided by radio.cpp / SX127x lib)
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

    // ---- data path ----
    bool queuePcm(const uint8_t* p, uint16_t n, unsigned long timeoutMs = 1000);

    // ---- RX audio callback ----
    using AudioCb = void (*)(void* ctx, const uint8_t* pcm, uint16_t len);
    void setAudioCallback(AudioCb cb, void* ctx) { audioCb = cb; audioCtx = ctx; }

private:
    AppState& state;
    static RadioDriver* instance_;
    // Radio state
    uint64_t freq = 432800000ULL;
    SemaphoreHandle_t isrSem;
    // Double buffer
    static constexpr size_t RADIO_BUF_SIZE = 320;
    uint8_t  bufA[RADIO_BUF_SIZE];
    uint8_t  bufB[RADIO_BUF_SIZE];
    uint8_t* fill    = bufA;
    uint8_t* air     = bufB;
    size_t   fillLen = 0;

    std::mutex              mtx;
    std::condition_variable cv;
    int dropCounter;
    // Shared with ISR
    volatile uint8_t* airbuffer = bufB;
    uint16_t bindex    = 0;
    volatile uint16_t curSize   = 0;
    volatile uint8_t  mode      = MODE_READY;
    volatile uint32_t isrTicks = 0;
    volatile uint32_t isrBuffersDone;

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