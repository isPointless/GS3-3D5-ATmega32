// machine.cpp - see machine.h.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "machine.h"

Machine machine;

static const uint32_t PRESENT_MS = 3000;
static const uint32_t ACK_MS     = 500;     // the machine answers within 50 ms

void Machine::begin(HardwareSerial& port, int rx, int tx)
{
    port_ = &port;
    port_->begin(GS3_BAUD, SERIAL_8N1, rx, tx);
    gs3_parser_init(&parser_);
}

bool Machine::present() const { return heard_ && millis() - heardAt_ < PRESENT_MS; }

void Machine::send(const uint8_t* frame, size_t length) { port_->write(frame, length); }

void Machine::loop()
{
    while (port_->available()) {
        gs3_frame f;
        if (gs3_parser_feed(&parser_, (uint8_t)port_->read(), &f)) handle(f);
    }
    // The scale's state every 0.1 s; it is also the machine's sign that we are here.
    if (millis() - moduleAt_ >= 100) {
        moduleAt_ = millis();
        uint8_t frame[GS3_MAX_FRAME];
        send(frame, gs3_encode_module(frame, seq_++, scaleLive_, false, scaleWeight_));
    }
}

void Machine::handle(const gs3_frame& f)
{
    if (f.type >= 0x80) return;             // our own frames: a loop-back on CN8
    heard_ = true;
    heardAt_ = millis();
    gs3_event e;
    gs3_ack   a;
    switch (f.type) {
    case GS3_HELLO:
        helloValid_ = gs3_decode_hello(&f, &hello_);
        helloCount_++;
        break;
    case GS3_STATUS:
        statusValid_ = gs3_decode_status(&f, &status_);
        break;
    case GS3_EVENT:
        if (!gs3_decode_event(&f, &e)) break;
        log_[logNext_] = { millis(), e };
        logNext_ = (logNext_ + 1) % LOG_SIZE;
        if (logCount_ < LOG_SIZE) logCount_++;
        if (e.code == GS3_EV_SETTING && e.arg <= GS3_ID_LAST) { values_[e.arg] = e.value; known_[e.arg] = true; }
        break;
    case GS3_ACK:
        if (gs3_decode_ack(&f, &a) && a.seq == ackSeq_ && a.type == ackType_) { ack_ = a; ackSeen_ = true; }
        break;
    case GS3_VALUES: {
        uint8_t ids[16];
        uint16_t vals[16];
        int n = gs3_decode_values(&f, ids, vals, 16);
        for (int i = 0; i < n; i++)
            if (ids[i] <= GS3_ID_LAST) { values_[ids[i]] = vals[i]; known_[ids[i]] = true; }
        break;
    }
    case GS3_COUNTERS:
        countersFresh_ = gs3_decode_counters(&f, &counters_);
        break;
    default:
        break;
    }
}

int Machine::log(Logged* out, int max) const
{
    int n = 0;
    for (int i = 1; i <= logCount_ && n < max; i++) out[n++] = log_[(logNext_ - i + LOG_SIZE) % LOG_SIZE];
    return n;
}

/* Keeps reading (and sending MODULE) while waiting, so nothing stalls. */
bool Machine::waitFor(uint32_t ms, bool (Machine::*done)() const)
{
    uint32_t start = millis();
    while (millis() - start < ms) {
        loop();
        if ((this->*done)()) return true;
        delay(2);
    }
    return false;
}

/* Sends a request and waits for its ACK (same SEQ and type). */
int Machine::exchange(const uint8_t* frame, size_t length, uint8_t* reason)
{
    ackSeq_  = frame[3];
    ackType_ = frame[2];
    ackSeen_ = false;
    send(frame, length);
    if (!waitFor(ACK_MS, &Machine::ackArrived)) return -1;
    if (reason) *reason = ack_.reason;
    return ack_.result;
}

int Machine::command(uint8_t code, uint8_t* reason)
{
    uint8_t f[GS3_MAX_FRAME];
    return exchange(f, gs3_encode_command(f, seq_++, code), reason);
}

int Machine::set(uint8_t id, uint16_t v, uint8_t* reason)
{
    uint8_t f[GS3_MAX_FRAME];
    int result = exchange(f, gs3_encode_set(f, seq_++, id, v), reason);
    if (result == GS3_DONE && id <= GS3_ID_LAST) { values_[id] = v; known_[id] = true; }
    return result;
}

int Machine::clock(uint8_t hour, uint8_t minute, uint8_t weekday, int second, uint8_t* reason)
{
    uint8_t f[GS3_MAX_FRAME];
    return exchange(f, gs3_encode_clock(f, seq_++, hour, minute, weekday, second), reason);
}

int Machine::text(uint8_t how, uint16_t seconds, const char* t, uint8_t* reason)
{
    uint8_t f[GS3_MAX_FRAME];
    return exchange(f, gs3_encode_text(f, seq_++, how, seconds, t), reason);
}

bool Machine::readSettings()
{
    known_[GS3_ID_LAST] = false;            // the last id comes in the last frame
    uint8_t frame[GS3_MAX_FRAME];
    send(frame, gs3_encode_get(frame, seq_++, GS3_GET_SETTINGS));
    return waitFor(1500, &Machine::settingsArrived);
}

bool Machine::readCounters()
{
    countersFresh_ = false;
    uint8_t frame[GS3_MAX_FRAME];
    send(frame, gs3_encode_get(frame, seq_++, GS3_GET_COUNTERS));
    return waitFor(1000, &Machine::countersArrived);
}
