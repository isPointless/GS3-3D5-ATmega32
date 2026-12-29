// GS3 IoT module: the link to the machine on CN8, a Bluetooth scale, and a web page on the
// local network. See README.md and ../firmware/docs/link-protocol.md.
//
// The machine never depends on this module: it decides everything itself, and carries on
// without it. The module only passes on the scale, the time, and what you set in the page.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <Arduino.h>
#include <ESPmDNS.h>
#include <WiFi.h>
#include "config.h"
#include "improv.h"
#include "machine.h"
#include "scale.h"
#include "timesync.h"
#include "web.h"

static void wifiBegin()
{
    WiFi.mode(WIFI_STA);
    WiFi.setHostname(DEVICE_NAME);
    WiFi.setAutoReconnect(true);
    WiFi.begin();                        // the network saved by Improv, if any
}

static void wifiLoop()
{
    static bool announced;
    bool up = WiFi.status() == WL_CONNECTED;
    if (up && !announced) {
        announced = true;
        MDNS.begin(DEVICE_NAME);
        MDNS.addService("http", "tcp", 80);
        Serial.printf("Wi-Fi: http://%s/ or http://%s.local/\n", WiFi.localIP().toString().c_str(), DEVICE_NAME);
    }
    if (!up) announced = false;
}

static void ledLoop()
{
    if (PIN_LED < 0) return;
    // on: machine and Wi-Fi both fine; slow blink: one of them missing
    bool fine = machine.present() && WiFi.status() == WL_CONNECTED;
    digitalWrite(PIN_LED, fine || (millis() / 500) % 2);
}

void setup()
{
    Serial.begin(115200);
    if (PIN_LED >= 0) pinMode(PIN_LED, OUTPUT);
    machine.begin(Serial1, PIN_LINK_RX, PIN_LINK_TX);
    scaleBegin();
    timeBegin();
    wifiBegin();
    improvBegin(Serial);
    webBegin();
    Serial.println(FIRMWARE_NAME " " FIRMWARE_VERSION);
}

void loop()
{
    improvLoop();
    machine.loop();

    // The scale only while the machine wants it: on, and its scale switched on (FN + 4).
    // Otherwise it is released, so a phone app can use it.
    scaleWant(machine.present() && machine.on() && machine.scaleSwitchOn());
    machine.scale(scaleLive(), scaleWeightX10());

    wifiLoop();
    timeLoop();
    webLoop();
    ledLoop();
    delay(1);
}
