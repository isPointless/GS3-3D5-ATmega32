# GS3 IoT module

An ESP32-S3 or ESP32-C6 on CN8 of the GS3's 3D5 board. It gives the machine:

- **A web page on your own network**: temperatures, heaters, the shot, alarms, all settings,
  the counters, and buttons to switch the machine on and off.
- **A Bluetooth scale**: a key taught with the scale stops at its weight. The module connects
  to the scale by itself when the machine is on, and lets it go when the machine is off.
- **The right time**: the machine's clock follows internet time.

The machine decides everything itself and never depends on the module. Without it, or when it
stops, the machine works exactly as without a module. The module can't start a drink: only the
keys do that. What goes over the wire: [../firmware/docs/link-protocol.md](../firmware/docs/link-protocol.md).

**Status: builds for both chips, not yet run on real hardware.** The protocol code is tested on a
computer and against the machine firmware in a simulator (see [Tests](#tests)).

## Connecting it

> [!CAUTION]
> The GS3 has mains voltage inside. Pull the plug before you open it, and read the safety
> notes in the [main README](../README.md).

CN8 carries the ATmega32's serial port at **5 V**. The ESP32 runs at 3.3 V, so both lines go
through a level shifter (for example a small BSS138 board).

| CN8 / ATmega32 | Level shifter | ESP32 |
|---|---|---|
| TXD, pin 10 | 5 V side → 3.3 V side | `PIN_LINK_RX` |
| RXD, pin 9 | 5 V side ← 3.3 V side | `PIN_LINK_TX` |
| GND | GND | GND |

- **Pins:** no board is chosen yet. Set `PIN_LINK_RX` and `PIN_LINK_TX` in
  [src/config.h](src/config.h) (GPIO 4 and 5 are placeholders).
- **First check that the board's logic ground is isolated from the mains:** with the plug out,
  the resistance from ATmega pin 6 to L and N must be open (megohms).
- **Power** the ESP32 from its own 5 V supply. With Wi-Fi and Bluetooth it takes up to about
  500 mA, and it isn't known yet what the 3D5's regulator can spare.
- Remove the 1.16 echo jumper from CN8. (If you forget, the machine notices it hears itself and
  stays quiet, but the module can't talk to it.)

## Building and flashing

Open this folder (`iot-module`) in VS Code with PlatformIO, or use the command line:

    pio run -e esp32-s3 -t upload      # or -e esp32-c6

PlatformIO fetches everything: the pioarduino platform (Arduino-ESP32 3.3.8), and the
[ESP32-BLEScale](https://github.com/isPointless/ESP32Arduino-BLEScale) library at a fixed commit.

## Wi-Fi

The first time, the module needs your Wi-Fi name and password. It takes them over its USB port
with [Improv](https://www.improv-wifi.com/):

1. Connect the module to a computer by USB.
2. Open **https://web.esphome.io** in Chrome or Edge, click **Connect** and choose its port.
3. Choose **Configure Wi-Fi**, pick your network and enter the password.
4. The page then shows the module's address. It is also reachable as **http://gs3.local/**.

Any other page with Improv over serial (for example one made with ESP Web Tools) works too.
The network is remembered. To change it, do the same again.

## The web page

| Part | What it does |
|---|---|
| Machine | Both boilers with their set temperature and heater output, the state, the shot (seconds, pulses, weight in the cup and target), alarms, the machine's clock. **Switch on**, **Switch off** (asks first), **Stop drink** |
| Scale | Which scale is connected, its weight and battery. **Save this scale**: from then on only this one is connected. **Connect to any scale** forgets it |
| Settings | Every setting, in real units: temperatures, pre-brewing, the taught volumes and weights, the scale settings, automatic on and off, the display. The technician settings are shown but can't be changed here |
| Time | Internet time, when it was last sent to the machine, the time zone. **Send time now** |
| Counters | Coffees in total and per key, hot water, since the last service, litres since the filter change |
| Events | The last 24 things that happened: keys, shots and how they ended, alarms, switching on and off |

Each change shows the machine's answer: done, out of range, or why it was refused (for
example a drink is running, or a menu is open on the machine). The machine limits how many
changes it accepts: 30, then one every 5 minutes.

**Only on your own network.** The page has no password. The module only answers devices in
its own subnet, and every request that changes something needs a header that a web page from
elsewhere can't send without asking first. Don't make it reachable from the internet (no port
forwarding).

## The scale

- **When:** the module connects while the machine is on and its scale is switched on (FN + 4 on
  the machine). When the machine goes off, or FN + 4 switches the scale off, the scale is let go,
  so a phone app can use it.
- **Which:** any supported scale it sees (Acaia, Bookoo, Felicita, Decent, Timemore, Varia and
  more, see the library), or only the saved one.
- **What the machine gets:** every 0.1 s whether the scale is live and its weight. A reading older
  than 0.4 s counts as "no scale". Teaching with the scale, and stopping at the weight, happen
  in the machine: see "IoT module and scale" in [the manual](../firmware/README.md).

## The time

The module gets the time from the internet (NTP) and sends it to the machine to the second:
when the machine starts, every hour, and when the machine's clock is 2 minutes off or has
stopped. Choose your time zone in the page (default UTC), so summer time changes by itself.
The machine's automatic on and off times follow this clock.

## Files

| File | |
|---|---|
| `lib/gs3link/` | The protocol in plain C: frames, checksum, every message. Usable without Arduino. MIT |
| `src/machine.*` | CN8: what the machine reports, requests with their answers, the scale's state every 0.1 s |
| `src/scale.*` | The scale, in its own task |
| `src/improv.*` | Wi-Fi setup over USB |
| `src/timesync.*` | Internet time to the machine |
| `src/web.*`, `src/web_page.h` | The web page and its API |
| `src/config.h` | Pins, names, timings |

## Tests

    cd test/host && make        # the protocol library on this computer: 27 checks

The library was also run against the real machine firmware in the simulator used for the
firmware tests (simavr): switching on, all 46 settings read, settings changed and refused, the
clock set, a weight shot stopped at 36.3 g, a text on the display, switching off. To run it
again: `make sim` in `firmware/`, then the bench scenario `lib` (see
[firmware/test/sim](../firmware/test/sim/README.md)).

Not tested yet: a real ESP32, a real scale, the web page in a browser, Improv with a real browser.

## Licence

This module's firmware is **GPL-3.0-or-later** ([LICENSE](LICENSE)), because it includes the
ESP32-BLEScale library, which is GPL-3.0. The protocol library `lib/gs3link` is MIT, like the
rest of this repository.
