// scale.h - the Bluetooth scale, in its own task (ESP32-BLEScale).
//
// Connects by itself while wanted: the machine is on and its scale is
// switched on (FN + 4). Otherwise the scale is released, so a phone app can
// use it. With a saved scale only that one is connected.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <Arduino.h>

struct ScaleInfo {
    bool    connected, connecting, live;
    String  name, mac, type;
    float   grams;
    int     battery;                    // %, -1 unknown
    String  savedName, savedMac;        // empty = any scale
};

void      scaleBegin();
void      scaleWant(bool want);          // connect (true) or release (false)
bool      scaleLive();                   // connected and a fresh reading
int16_t   scaleWeightX10();
ScaleInfo scaleInfo();
bool      scaleSaveConnected();          // only this one from now on; false: none connected
void      scaleForget();                 // any scale again
