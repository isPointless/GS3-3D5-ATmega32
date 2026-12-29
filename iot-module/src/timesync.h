// timesync.h - internet time (NTP) for the machine's clock.
// Sent when the machine starts, every hour, and when its clock is off or stopped.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <Arduino.h>

void   timeBegin();
void   timeLoop();
bool   timeKnown();                      // NTP has answered
String timeZone();                       // POSIX TZ, e.g. "CET-1CEST,M3.5.0,M10.5.0/3"
void   timeSetZone(const String& tz);    // stored, applied, and sent to the machine
bool   timeSendNow();                    // false: no time yet, or the machine didn't answer
String timeNowText();                    // "2026-12-29 18:04:11"
uint32_t timeSentAgoS();                 // since the last send, 0 = never
