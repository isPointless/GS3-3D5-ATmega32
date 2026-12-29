// web.cpp - see web.h. The page itself is in web_page.h.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <WebServer.h>
#include <WiFi.h>
#include "config.h"
#include "machine.h"
#include "scale.h"
#include "timesync.h"
#include "web.h"
#include "web_page.h"

static WebServer server(80);

/* ---- A little JSON -------------------------------------------------------- */

static String quoted(const String& s)
{
    String o = "\"";
    for (size_t i = 0; i < s.length(); i++) {
        char c = s[i];
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if ((uint8_t)c < 0x20) { char e[8]; snprintf(e, sizeof e, "\\u%04x", c); o += e; }
        else o += c;
    }
    return o + "\"";
}
static String field(const char* name, long v)          { return quoted(name) + ":" + String(v); }
static String field(const char* name, bool v)          { return quoted(name) + ":" + (v ? "true" : "false"); }
static String field(const char* name, const String& v) { return quoted(name) + ":" + quoted(v); }
static String field(const char* name, float v)         { return quoted(name) + ":" + String(v, 1); }

static void json(const String& body) { server.send(200, "application/json", body); }
static void result(int r, uint8_t why) { json("{" + field("result", (long)r) + "," + field("reason", (long)why) + "}"); }

/* ---- Who may ask ------------------------------------------------------------ */

static bool allowed(bool changes)
{
    IPAddress client = server.client().remoteIP(), me = WiFi.localIP(), mask = WiFi.subnetMask();
    bool lan = ((uint32_t)client & (uint32_t)mask) == ((uint32_t)me & (uint32_t)mask);
    if (!lan) { server.send(403, "text/plain", "local network only"); return false; }
    if (changes && server.header("X-GS3") != "1") { server.send(403, "text/plain", "header X-GS3 missing"); return false; }
    return true;
}

/* ---- Pages -------------------------------------------------------------------- */

static void page()
{
    if (!allowed(false)) return;
    server.send_P(200, "text/html", WEB_PAGE);
}

static String statusJson()
{
    const gs3_status& s = machine.status();
    String o = "{";
    o += field("time_ms", (long)s.time_ms) + "," + field("state", (long)s.state) + ",";
    o += field("flags", (long)s.flags) + "," + field("phase", (long)s.phase) + ",";
    o += field("activity", (long)s.activity) + "," + field("coffee", (long)s.coffee) + ",";
    o += field("steam", (long)s.steam) + "," + field("coffee_set", (long)s.coffee_set) + ",";
    o += field("steam_set", (long)s.steam_set) + "," + field("coffee_pid", (long)s.coffee_pid) + ",";
    o += field("steam_pid", (long)s.steam_pid) + "," + field("outputs", (long)s.outputs) + ",";
    o += field("lights", (long)s.lights) + "," + field("alarms", (long)s.alarms) + ",";
    o += field("shot_seconds", (long)s.shot_seconds) + "," + field("shot_pulses", (long)s.shot_pulses) + ",";
    o += field("stop_at", (long)s.stop_at) + "," + field("cup", (long)s.cup) + ",";
    o += field("target", (long)s.target) + "," + field("warmup_left", (long)s.warmup_left) + ",";
    o += field("hour", (long)s.hour) + "," + field("minute", (long)s.minute) + ",";
    o += field("weekday", (long)s.weekday) + "," + field("last_end", (long)s.last_end) + ",";
    o += field("text", (long)s.text) + "}";
    return o;
}

static void state()
{
    if (!allowed(false)) return;
    String o = "{\"machine\":{";
    o += field("present", machine.present()) + "," + field("valid", machine.statusValid());
    if (machine.helloValid())
        o += "," + field("firmware", String(machine.hello().major) + "." + String(machine.hello().minor))
           + "," + field("power_key", (long)machine.hello().power_key);
    if (machine.statusValid()) o += ",\"status\":" + statusJson();
    o += "},\"scale\":{";
    ScaleInfo i = scaleInfo();
    o += field("connected", i.connected) + "," + field("connecting", i.connecting) + ",";
    o += field("live", i.live) + "," + field("name", i.name) + "," + field("mac", i.mac) + ",";
    o += field("type", i.type) + "," + field("grams", i.grams) + "," + field("battery", (long)i.battery) + ",";
    o += field("saved_name", i.savedName) + "," + field("saved_mac", i.savedMac) + "},";
    o += "\"time\":{" + field("known", timeKnown()) + "," + field("now", timeNowText()) + ",";
    o += field("zone", timeZone()) + "," + field("sent_ago", (long)timeSentAgoS()) + "},";
    o += "\"module\":{" + field("version", String(FIRMWARE_VERSION)) + "," + field("rssi", (long)WiFi.RSSI()) + ",";
    o += field("uptime", (long)(millis() / 1000)) + "},\"events\":[";
    Machine::Logged log[Machine::LOG_SIZE];
    int n = machine.log(log, Machine::LOG_SIZE);
    for (int k = 0; k < n; k++) {
        if (k) o += ",";
        o += "{" + field("ago", (long)((millis() - log[k].at) / 1000)) + "," + field("code", (long)log[k].event.code) + ",";
        o += field("arg", (long)log[k].event.arg) + "," + field("value", (long)log[k].event.value) + ",";
        o += field("value2", (long)log[k].event.value2) + "}";
    }
    json(o + "]}");
}

static void settings()
{
    if (!allowed(false)) return;
    bool ok = machine.readSettings();
    String o = "{" + field("ok", ok) + "," + field("fahrenheit", machine.fahrenheit()) + ",\"values\":{";
    bool first = true;
    for (uint8_t id = 1; id <= GS3_ID_LAST; id++) {
        if (!machine.valueKnown(id)) continue;
        if (!first) o += ",";
        first = false;
        o += quoted(String(id)) + ":" + String(machine.value(id));
    }
    json(o + "}}");
}

static void counters()
{
    if (!allowed(false)) return;
    bool ok = machine.readCounters();
    const gs3_counters& c = machine.counters();
    String o = "{" + field("ok", ok) + "," + field("total", (long)c.total) + ",\"per_key\":[";
    for (int k = 0; k < 5; k++) o += String(k ? "," : "") + String(c.per_key[k]);
    o += "]," + field("hot_water", (long)c.hot_water) + "," + field("since_service", (long)c.since_service) + ",";
    json(o + field("filter_litres", (long)c.filter_litres) + "}");
}

static void set()
{
    if (!allowed(true)) return;
    long id = server.arg("id").toInt(), value = server.arg("value").toInt();
    if (id < 1 || id > GS3_ID_LAST || value < 0 || value > 65535) { result(GS3_OUT_OF_RANGE, 0); return; }
    uint8_t why = 0;
    int r = machine.set(id, value, &why);
    result(r, why);
}

static void power()
{
    if (!allowed(true)) return;
    uint8_t why = 0;
    int r = machine.command(server.arg("on") == "1" ? GS3_CMD_ON : GS3_CMD_OFF, &why);
    result(r, why);
}

static void stop()
{
    if (!allowed(true)) return;
    uint8_t why = 0;
    int r = machine.command(GS3_CMD_STOP, &why);
    result(r, why);
}

static void scaleSave()   { if (allowed(true)) json("{" + field("ok", scaleSaveConnected()) + "}"); }
static void scaleForgetIt() { if (allowed(true)) { scaleForget(); json("{\"ok\":true}"); } }

static void zone()
{
    if (!allowed(true)) return;
    String tz = server.arg("zone");
    tz.trim();
    if (tz.length() > 60) { result(GS3_OUT_OF_RANGE, 0); return; }
    timeSetZone(tz);
    json("{" + field("ok", true) + "}");
}

static void sendTime() { if (allowed(true)) json("{" + field("ok", timeSendNow()) + "}"); }

void webBegin()
{
    static const char* headers[] = { "X-GS3" };
    server.collectHeaders(headers, 1);
    server.on("/", HTTP_GET, page);
    server.on("/api/state", HTTP_GET, state);
    server.on("/api/settings", HTTP_GET, settings);
    server.on("/api/counters", HTTP_GET, counters);
    server.on("/api/set", HTTP_POST, set);
    server.on("/api/power", HTTP_POST, power);
    server.on("/api/stop", HTTP_POST, stop);
    server.on("/api/scale/save", HTTP_POST, scaleSave);
    server.on("/api/scale/forget", HTTP_POST, scaleForgetIt);
    server.on("/api/time/zone", HTTP_POST, zone);
    server.on("/api/time/send", HTTP_POST, sendTime);
    server.onNotFound([] { server.send(404, "text/plain", "not found"); });
    server.begin();
}

void webLoop() { server.handleClient(); }
