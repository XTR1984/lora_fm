#pragma once
#include "packet_parser.h"
#include "command_dispatcher.h"
#include "radio.h"
#include "transport.h"
#include "app_state.h"
#include <vector>
#include "Arduino.h"

class App {
public:
    App(RadioDriver& radio, AppState& state) : state_(state), radio_(radio), cmd_(radio, state_) {}

    void addTransport(TransportBase* t);
    TransportBase* getTransport(char *name);
    void start();
    void stop();

private:
    struct Channel {
        App*           app;
        TransportBase* transport;
        PacketParser   parser;
        uint8_t        seq;        // audio TX seq for this channel
        bool           ready;      // has a live peer
        TaskHandle_t   taskHandle;
        volatile bool  running;
    };

    RadioDriver&          radio_;
    AppState&             state_;
    CommandDispatcher     cmd_;
    std::vector<Channel*> channels_;

    uint32_t rxbytesTotal = 0;
    uint32_t txbytesTotal = 0;
    uint32_t lastReport = millis();
    uint32_t rxbytesAtLastReport = 0;
    uint32_t txbytesAtLastReport = 0;

    Channel* active_ = nullptr;    // only one at a time

    static void channelEntry(void* arg);
    void runChannel(Channel* ch);
    void onPacket(Channel* ch, const PacketView& v);
    void sendAck(Channel* ch, uint8_t seq,
                 const uint8_t* p, uint16_t n);
    void sendReport(Channel* ch, uint8_t seq, const uint8_t* msg);                  
    bool sendAudio(Channel* ch, const uint8_t* p, uint16_t n);
    static void onRadioAudio(void* ctx, const uint8_t* pcm, uint16_t len);

    bool acquire(Channel* ch);     // try to become active
    void release(Channel* ch);     // give up active
};