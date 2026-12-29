// config.h - everything that depends on the board or that you may want to change.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// ---- Pins ---------------------------------------------------------------
// No board is chosen yet: these are placeholders, set them for yours.
// CN8 on the 3D5 board is 5 V logic: use a level shifter for BOTH lines.
#define PIN_LINK_RX   4     // <- machine TXD, ATmega32 pin 10 (PD1)
#define PIN_LINK_TX   5     // -> machine RXD, ATmega32 pin 9  (PD0)
#define PIN_LED      -1     // optional status LED, -1 = none

// ---- Names --------------------------------------------------------------
#define DEVICE_NAME       "gs3"      // host name: http://gs3.local/
#define FIRMWARE_NAME     "GS3 IoT module"
#define FIRMWARE_VERSION  "0.1"

// ---- Behaviour ----------------------------------------------------------
#define DEFAULT_TIMEZONE  "UTC0"     // POSIX TZ, set in the web page
#define NTP_SERVER_1      "pool.ntp.org"
#define NTP_SERVER_2      "time.cloudflare.com"
#define CLOCK_RESEND_MS   (60UL * 60 * 1000)     // send the time again every hour
#define CLOCK_DRIFT_MIN   2                      // or when the machine is this many minutes off
#define SCALE_FRESH_MS    400                    // a reading older than this: scale not live
