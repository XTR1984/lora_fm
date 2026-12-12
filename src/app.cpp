#include "app.h"
#include "debug.h"
#include <lwip/sockets.h>
#include <lwip/netdb.h>
void App::addTransport(TransportBase* t) {
    auto* ch = new Channel{};
    ch->app       = this;
    ch->transport = t;
    ch->seq       = 0;
    ch->ready     = false;
    ch->running   = false;
    ch->parser.setCallback([this, ch](const PacketView& v) {
        onPacket(ch, v);
    });
    channels_.push_back(ch);
}

void App::start() {
    for (auto* ch : channels_) {
        ch->running = true;
        BaseType_t ok = xTaskCreatePinnedToCore(
        &App::channelEntry,
        ch->transport->name(),
        8192,          
        ch,          
        5,             
        &ch->taskHandle,
        1              
       );
        if (ok != pdPASS) {
            Serial.printf("[%s] task create failed\n", ch->transport->name());
            ch->running = false;
        }
    }

    radio_.setAudioCallback(&App::onRadioAudio, this);
}


TransportBase* App::getTransport(char *name){
    if (!name) return nullptr;
    for (auto* ch : channels_) {
        TransportBase* t = ch->transport;
        if(strcmp(t->name(), name)==0) return t;
    }    
    return nullptr;
}

void App::channelEntry(void* arg) {
    auto* ch = static_cast<Channel*>(arg);
    ch->app->runChannel(ch);
    vTaskDelete(nullptr);   // must not return
}


void App::runChannel(Channel* ch) {
    TransportBase* t = ch->transport;
    Serial.printf("[%s] channel started\n", t->name());
    
    while(true)
    while (ch->running && !state_.do_quit) {
        uint8_t b;
        uint8_t buf[1024];
        int r;
        int budget = 10;
        while (budget-- > 0) { //  && (r = t->readByte(b)) == 1){
            //int n = t->read(buf, sizeof(buf), 100);
            int got = t->read(buf, 256,100);
            if (got>0){
                for (int i = 0; i < got; ++i) {
                    ch->parser.feedByte(buf[i]);
                    rxbytesTotal++;
                }
            }
            //ch->parser.feedByte(b);
            
            #ifdef CHANNELREPORT
            
            uint32_t now = millis();
            if (now - lastReport >= 1000) {
                uint32_t delta_rx = rxbytesTotal - rxbytesAtLastReport;
                uint32_t delta_tx = txbytesTotal - txbytesAtLastReport;
                Serial.printf("%u: [%s] rx rate: %u B/s  tx_rate: %u B/s \n", now, t->name(), delta_rx, delta_tx);
                rxbytesAtLastReport = rxbytesTotal;
                txbytesAtLastReport = txbytesTotal;
                lastReport = now;

                #ifdef CPUUSAGEREPORT
                char sb[1024];
                vTaskGetRunTimeStats(sb);
                Serial.println(sb);
                #endif

            }
            #endif

            // #ifdef TCPREPORT
            // TransportBase* t = getTransport("TCP");
            // uint32_t now = millis();
            // uint8_t rep[250];
            // if (now - lastReport >= 1000) {
            //     uint32_t delta_rx = rxbytesTotal - rxbytesAtLastReport;
            //     uint32_t delta_tx = txbytesTotal - txbytesAtLastReport;
            //     int len =  sprintf((char*) rep, "%u: [%s] rx rate: %u B/s  tx_rate: %u B/s \n", now, t->name(), delta_rx, delta_tx);
            //     t->write(rep, len ,1000);
            //     rxbytesAtLastReport = rxbytesTotal;
            //     txbytesAtLastReport = txbytesTotal;
            //     lastReport = now;

            // }
            // #endif


        }

        if (r < 0) {
            Serial.printf("[%s] peer disconnected\n", t->name());
            release(ch);
            t->disconnect();
            ch->ready = false;
            
        }

        vTaskDelay(1 / portTICK_PERIOD_MS);


    }

    Serial.printf("[%s] channel stopped\n", t->name());
}

void App::stop() {
    for (auto* ch : channels_) ch->running = false;
    for (auto* ch : channels_) {
        if (ch->taskHandle) {
            vTaskDelete(ch->taskHandle);
            ch->taskHandle = nullptr;
        }
    }
}


bool App::acquire(Channel* ch) {
    if (active_ == ch) return true;         // already active
    if (active_ != nullptr) return false;   // someone else is active
    active_ = ch;
    return true;
}

void App::release(Channel* ch) {
    if (active_ == ch) active_ = nullptr;
}


void App::sendReport(Channel* ch, uint8_t seq, const uint8_t* msg) {
    uint8_t enc[PKT_MAX_ENCODED];
    size_t encLen = buildPacket(PktType::Ack, seq, msg, sizeof(msg),
                                enc, sizeof(enc));
    if (encLen) ch->transport->write(enc, encLen, 1000);
}


void App::sendAck(Channel* ch, uint8_t seq,
                  const uint8_t* p, uint16_t n) {
    uint8_t enc[PKT_MAX_ENCODED];
    size_t encLen = buildPacket(PktType::Ack, seq, p, n,
                                enc, sizeof(enc));
    if (encLen) ch->transport->write(enc, encLen, 1000);
}

bool App::sendAudio(Channel* ch, const uint8_t* p, uint16_t n) {
    // if n > PKT_MAX_PAYLOAD, split into chunks
    while (n > 0) {
        uint16_t chunk = (n > 160) ? 160 : n;
        uint8_t enc[PKT_MAX_ENCODED];
        size_t encLen = buildPacket(PktType::Pcm, ch->seq++, p, chunk, enc, sizeof(enc));
        if (encLen == 0) return false;
        if (ch->transport->write(enc, encLen,200) < 0) return false; 
        txbytesTotal+=encLen;
        p += chunk;
        n -= chunk;
    }
    return true;
}

void App::onRadioAudio(void* ctx, const uint8_t* pcm, uint16_t len) {
    auto* self = static_cast<App*>(ctx);  
    if (!self->active_) return;
    if (self->active_ && !self->sendAudio(self->active_, pcm, len)) {
        // channel dead — stop RX
        Channel* ch = self->active_;
        self->radio_.endStream();        
        self->release(ch);
        ch->transport->disconnect();
    }
}


void App::onPacket(Channel* ch, const PacketView& v) {
    if (v.type == PktType::Cmd) {
        // Try to become the active channel.
        if (!acquire(ch)) {
            // Someone else is active — reject.
            uint8_t rej[2] = { (uint8_t)v.payload[0], 1 /*busy*/ };
            sendAck(ch, v.seq, rej, 2);
            return;
        }

        uint8_t resp[PKT_MAX_PAYLOAD];
        uint16_t respLen = 0;
        if (cmd_.handle(v.payload, (uint8_t)v.payloadLen, resp, respLen)){
            sendAck(ch, v.seq, resp, respLen);
        }
        return;
    }

    // Audio ingress: only active channel may push frames.
    if (active_ == ch) {
        switch (v.type) {
        case PktType::Pcm:
            radio_.queuePcm(v.payload, v.payloadLen);   
            break;
        case PktType::Adpcm:
            // radio_.queueAdpcm(v.payload, v.payloadLen);
            break;
        default:
            break;
        }
    }
}