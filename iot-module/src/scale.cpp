// scale.cpp - see scale.h.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <BLEScale.h>
#include <Preferences.h>
#include <mutex>
#include "config.h"
#include "scale.h"

static BLEScale      scale(false);
static volatile bool wanted = false;
static std::mutex    savedLock;          // these, between the web and the scale task:
static String        savedMac, savedName;
static String        connMac, connName, connType;   // copied when a connection is made

static String savedMacCopy()
{
    std::lock_guard<std::mutex> lock(savedLock);
    return savedMac;
}

// The only place that calls manage(): connecting can block for a moment.
static void scaleTask(void*)
{
    NimBLEDevice::init("");
    for (;;) {
        bool   want = wanted;
        String mac  = savedMacCopy();
        if (scale.manage(want, want, mac)) {
            std::lock_guard<std::mutex> lock(savedLock);
            connMac  = scale.connected_mac;
            connName = scale.connected_name;
            connType = BLEScale::typeName(scale.getType());
            Serial.printf("Scale connected: %s %s (%s)\n", connName.c_str(), connMac.c_str(), connType.c_str());
        }
        // connected to another one than the saved scale: let it go
        if (scale.isConnected() && mac.length() && !scale.connected_mac.equalsIgnoreCase(mac))
            scale.requestDisconnect();
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

void scaleBegin()
{
    Preferences p;
    p.begin("scale", true);
    savedMac  = p.getString("mac", "");
    savedName = p.getString("name", "");
    p.end();
    xTaskCreatePinnedToCore(scaleTask, "scale", 8192, nullptr, 1, nullptr, 0);
}

void scaleWant(bool want) { wanted = want; }

bool scaleLive() { return wanted && scale.isConnected() && scale.msSinceWeight() < SCALE_FRESH_MS; }

int16_t scaleWeightX10()
{
    float g = scale.getWeight() * 10.0f;
    if (g > 30000.0f)  g = 30000.0f;
    if (g < -30000.0f) g = -30000.0f;
    return (int16_t)lroundf(g);
}

ScaleInfo scaleInfo()
{
    ScaleInfo i;
    i.connected  = scale.isConnected();
    i.connecting = scale.isConnecting();
    i.live       = scaleLive();
    i.grams      = scale.getWeight();
    i.battery    = scale.getBatteryLevel();
    std::lock_guard<std::mutex> lock(savedLock);
    i.name       = i.connected ? connName : "";
    i.mac        = i.connected ? connMac : "";
    i.type       = i.connected ? connType : "";
    i.savedMac   = savedMac;
    i.savedName  = savedName;
    return i;
}

bool scaleSaveConnected()
{
    if (!scale.isConnected()) return false;
    String mac, name;
    {
        std::lock_guard<std::mutex> lock(savedLock);
        savedMac  = mac  = connMac;
        savedName = name = connName;
    }
    if (!mac.length()) return false;
    Preferences p;
    p.begin("scale", false);
    p.putString("mac", mac);
    p.putString("name", name);
    p.end();
    return true;
}

void scaleForget()
{
    {
        std::lock_guard<std::mutex> lock(savedLock);
        savedMac  = "";
        savedName = "";
    }
    Preferences p;
    p.begin("scale", false);
    p.clear();
    p.end();
}
