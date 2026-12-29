// improv.cpp - see improv.h.
//
// A packet: "IMPROV", version 1, type, length, data, checksum (sum of all bytes before it).
// Types: 1 current state, 2 error state, 3 RPC command (from the browser), 4 RPC result.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <WiFi.h>
#include "config.h"
#include "improv.h"

enum { TYPE_STATE = 1, TYPE_ERROR, TYPE_RPC, TYPE_RESULT };
enum { STATE_READY = 2, STATE_PROVISIONING, STATE_PROVISIONED };
enum { ERR_NONE = 0, ERR_INVALID_RPC, ERR_UNKNOWN_RPC, ERR_UNABLE_TO_CONNECT, ERR_UNKNOWN = 0xFF };
enum { RPC_WIFI = 1, RPC_STATE, RPC_INFO, RPC_SCAN };

static const uint32_t CONNECT_MS = 20000;

static Stream*  io;
static uint8_t  in[9 + 255 + 1];            // the largest packet
static uint16_t got;
static bool     provisioning;
static uint32_t provisioningSince;

#if defined(CONFIG_IDF_TARGET_ESP32S3)
static const char* CHIP = "ESP32-S3";
#elif defined(CONFIG_IDF_TARGET_ESP32C6)
static const char* CHIP = "ESP32-C6";
#else
static const char* CHIP = "ESP32";
#endif

static void sendPacket(uint8_t type, const uint8_t* data, uint8_t length)
{
    uint8_t p[9 + 255 + 2] = { 'I', 'M', 'P', 'R', 'O', 'V', 1, type, length };
    memcpy(p + 9, data, length);
    uint8_t sum = 0;
    for (int i = 0; i < 9 + length; i++) sum += p[i];
    p[9 + length] = sum;
    p[10 + length] = '\n';
    io->write(p, 11 + length);
}

static void sendState(uint8_t state) { sendPacket(TYPE_STATE, &state, 1); }
static void sendError(uint8_t error) { sendPacket(TYPE_ERROR, &error, 1); }

/* RPC result: command, total length, then length-prefixed strings */
static void sendResult(uint8_t command, const String* strings, int count)
{
    uint8_t d[255];
    uint16_t n = 2;
    for (int i = 0; i < count; i++) {
        uint8_t len = strings[i].length() > 60 ? 60 : strings[i].length();
        if (n + 1 + len > sizeof d) break;
        d[n++] = len;
        memcpy(d + n, strings[i].c_str(), len);
        n += len;
    }
    d[0] = command;
    d[1] = n - 2;
    sendPacket(TYPE_RESULT, d, n);
}

static String url() { return "http://" + WiFi.localIP().toString() + "/"; }

static void handleRpc(const uint8_t* d, uint8_t length)
{
    if (length < 2 || d[1] + 2 > length) { sendError(ERR_INVALID_RPC); return; }
    uint8_t command = d[0];
    const uint8_t* data = d + 2;
    uint8_t n = d[1];
    switch (command) {
    case RPC_WIFI: {
        if (n < 1 || data[0] + 1 > n) { sendError(ERR_INVALID_RPC); return; }
        uint8_t ssidLen = data[0];
        uint8_t passLen = ssidLen + 1 < n ? data[1 + ssidLen] : 0;
        if (ssidLen + 2 + passLen > n) { sendError(ERR_INVALID_RPC); return; }
        String ssid((const char*)data + 1, ssidLen), pass((const char*)data + 2 + ssidLen, passLen);
        sendError(ERR_NONE);
        sendState(STATE_PROVISIONING);
        WiFi.persistent(true);
        WiFi.begin(ssid.c_str(), pass.c_str());
        provisioning = true;
        provisioningSince = millis();
        break;
    }
    case RPC_STATE:
        if (WiFi.status() == WL_CONNECTED) {
            sendState(STATE_PROVISIONED);
            String u = url();
            sendResult(RPC_STATE, &u, 1);
        } else {
            sendState(provisioning ? STATE_PROVISIONING : STATE_READY);
        }
        break;
    case RPC_INFO: {
        String info[4] = { FIRMWARE_NAME, FIRMWARE_VERSION, CHIP, DEVICE_NAME };
        sendResult(RPC_INFO, info, 4);
        break;
    }
    case RPC_SCAN: {
        int found = WiFi.scanNetworks();
        for (int i = 0; i < found; i++) {
            String net[3] = { WiFi.SSID(i), String(WiFi.RSSI(i)), WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "NO" : "YES" };
            sendResult(RPC_SCAN, net, 3);
        }
        sendResult(RPC_SCAN, nullptr, 0);   // empty: end of the list
        WiFi.scanDelete();
        break;
    }
    default:
        sendError(ERR_UNKNOWN_RPC);
    }
}

/* Collects bytes until a whole packet is there. Other bytes are ignored. */
static void receive(uint8_t b)
{
    static const char header[] = "IMPROV";
    if (got < 6) {
        if (b == (uint8_t)header[got]) in[got++] = b;
        else got = (b == 'I') ? (in[0] = b, 1) : 0;
        return;
    }
    in[got++] = b;
    if (got < 9) return;
    uint16_t total = 9 + in[8] + 1;             // with the checksum
    if (got < total) return;
    got = 0;
    uint8_t sum = 0;
    for (uint16_t i = 0; i < total - 1; i++) sum += in[i];
    if (in[6] != 1) return;                     // version
    if (sum != in[total - 1]) { sendError(ERR_INVALID_RPC); return; }
    if (in[7] == TYPE_RPC) handleRpc(in + 9, in[8]);
}

void improvBegin(Stream& port) { io = &port; }

void improvLoop()
{
    while (io->available()) receive((uint8_t)io->read());
    if (!provisioning) return;
    if (WiFi.status() == WL_CONNECTED) {
        provisioning = false;
        sendState(STATE_PROVISIONED);
        String u = url();
        sendResult(RPC_WIFI, &u, 1);
    } else if (millis() - provisioningSince > CONNECT_MS) {
        provisioning = false;
        sendError(ERR_UNABLE_TO_CONNECT);
        sendState(STATE_READY);
    }
}
