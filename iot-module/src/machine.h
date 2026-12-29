// machine.h - the GS3 on CN8: what it reports, and requests to it.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <Arduino.h>
#include "gs3link.h"

class Machine {
public:
    void begin(HardwareSerial& port, int rx, int tx);
    void loop();                                 // read frames, send MODULE every 0.1 s

    bool present() const;                        // heard from it in the last 3 s
    bool on() const { return statusValid_ && status_.state >= GS3_FILLING; }
    bool scaleSwitchOn() const { return statusValid_ && (status_.activity & GS3_ACT_SCALE_ON); }
    bool fahrenheit() const { return status_.flags & GS3_FLAG_FAHRENHEIT; }

    const gs3_status&   status() const   { return status_; }
    bool                statusValid() const { return statusValid_; }
    const gs3_hello&    hello() const    { return hello_; }
    bool                helloValid() const { return helloValid_; }
    const gs3_counters& counters() const { return counters_; }
    bool                valueKnown(uint8_t id) const { return id <= GS3_ID_LAST && known_[id]; }
    uint16_t            value(uint8_t id) const { return id <= GS3_ID_LAST ? values_[id] : 0; }
    uint32_t            helloCount() const { return helloCount_; }   // a new HELLO = machine restarted

    // Requests: the ACK result (GS3_DONE ...), or -1 when the machine didn't answer.
    int command(uint8_t code, uint8_t* reason = nullptr);
    int set(uint8_t id, uint16_t value, uint8_t* reason = nullptr);
    int clock(uint8_t hour, uint8_t minute, uint8_t weekday, int second, uint8_t* reason = nullptr);
    int text(uint8_t how, uint16_t seconds, const char* text, uint8_t* reason = nullptr);
    bool readSettings();                         // GET settings, waits for all of them
    bool readCounters();

    void scale(bool live, int16_t grams_x10) { scaleLive_ = live; scaleWeight_ = grams_x10; }

    struct Logged { uint32_t at; gs3_event event; };
    static const int LOG_SIZE = 24;
    int log(Logged* out, int max) const;         // newest first

private:
    void handle(const gs3_frame& f);
    void send(const uint8_t* frame, size_t length);
    int  exchange(const uint8_t* frame, size_t length, uint8_t* reason);   // send, wait for its ACK
    bool waitFor(uint32_t ms, bool (Machine::*done)() const);
    bool ackArrived() const { return ackSeen_; }
    bool settingsArrived() const { return known_[GS3_ID_LAST]; }
    bool countersArrived() const { return countersFresh_; }

    HardwareSerial* port_ = nullptr;
    gs3_parser parser_{};
    uint8_t  seq_ = 0;
    uint32_t heardAt_ = 0, moduleAt_ = 0;
    bool     heard_ = false;

    gs3_status   status_{};
    bool         statusValid_ = false;
    gs3_hello    hello_{};
    bool         helloValid_ = false;
    uint32_t     helloCount_ = 0;
    gs3_counters counters_{};
    bool         countersFresh_ = false;
    uint16_t     values_[GS3_ID_LAST + 1] = {};
    bool         known_[GS3_ID_LAST + 1] = {};

    uint8_t  ackSeq_ = 0, ackType_ = 0;
    bool     ackSeen_ = false;
    gs3_ack  ack_{};

    bool     scaleLive_ = false;
    int16_t  scaleWeight_ = 0;

    Logged   log_[LOG_SIZE] = {};
    int      logCount_ = 0, logNext_ = 0;
};

extern Machine machine;
