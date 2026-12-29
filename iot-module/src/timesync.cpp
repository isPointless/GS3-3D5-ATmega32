// timesync.cpp - see timesync.h.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <Preferences.h>
#include <WiFi.h>
#include <time.h>
#include "config.h"
#include "machine.h"
#include "timesync.h"

static String   zone;
static bool     started;
static uint32_t sentAt;
static bool     sentOnce;
static uint32_t helloSeen;
static uint32_t triedAt;

static void applyZone()
{
    configTzTime(zone.c_str(), NTP_SERVER_1, NTP_SERVER_2);
    started = true;
}

void timeBegin()
{
    Preferences p;
    p.begin("time", true);
    zone = p.getString("tz", DEFAULT_TIMEZONE);
    p.end();
}

bool timeKnown() { return time(nullptr) > 1700000000; }     // after November 2023

String timeZone() { return zone; }

void timeSetZone(const String& tz)
{
    zone = tz.length() ? tz : String(DEFAULT_TIMEZONE);
    Preferences p;
    p.begin("time", false);
    p.putString("tz", zone);
    p.end();
    applyZone();
    timeSendNow();
}

String timeNowText()
{
    if (!timeKnown()) return "";
    time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    char s[24];
    strftime(s, sizeof s, "%Y-%m-%d %H:%M:%S", &t);
    return s;
}

bool timeSendNow()
{
    if (!timeKnown() || !machine.present()) return false;
    time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    uint8_t weekday = t.tm_wday == 0 ? 7 : t.tm_wday;      // machine: 1 = Monday ... 7 = Sunday
    int result = machine.clock(t.tm_hour, t.tm_min, weekday, t.tm_sec);
    triedAt = millis();
    if (result != GS3_DONE) return false;
    sentAt = millis();
    sentOnce = true;
    return true;
}

uint32_t timeSentAgoS() { return sentOnce ? (millis() - sentAt) / 1000 : 0; }

/* Minutes between the machine's clock and ours, within a day. */
static int driftMinutes()
{
    time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    const gs3_status& s = machine.status();
    int d = (t.tm_hour * 60 + t.tm_min) - (s.hour * 60 + s.minute);
    if (d < 0) d = -d;
    return d > 720 ? 1440 - d : d;
}

void timeLoop()
{
    if (!started && WiFi.status() == WL_CONNECTED) applyZone();
    if (!timeKnown() || !machine.present() || !machine.statusValid()) return;
    if (millis() - triedAt < 60000 && triedAt) return;        // at most once a minute
    bool restarted = machine.helloCount() != helloSeen;
    bool stopped   = !(machine.status().flags & GS3_FLAG_CLOCK_RUNS);
    bool due       = !sentOnce || millis() - sentAt >= CLOCK_RESEND_MS;
    if (restarted || stopped || due || driftMinutes() >= CLOCK_DRIFT_MIN) {
        helloSeen = machine.helloCount();
        timeSendNow();
    }
}
