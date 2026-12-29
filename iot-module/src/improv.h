// improv.h - Wi-Fi setup over the USB serial port with Improv (https://www.improv-wifi.com/serial/),
// for example from ESP Web Tools or web.esphome.io. Never blocks.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <Arduino.h>

void improvBegin(Stream& port);
void improvLoop();
