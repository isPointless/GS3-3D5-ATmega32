# GS3 firmware: manual and technical notes

Installing: see the [main README](../README.md).

Readable C firmware for the Gicar 3D5 board (ATmega32, 11.0592 MHz) in a
La Marzocco GS3 AV. It was written by studying firmware 1.16 (120 s version)
and behaves the same way, except for the differences listed below.

**Status: v0.3, tested in a simulator** (see [Tests](#tests)).

## Build
    make        # new keypad: power on key 3
    make old    # original keypad: power on key 6
Needs avr-gcc and avr-libc. Options are in `src/config.h`.

Or with PlatformIO: open this folder (`firmware`) and press Build, or run
`pio run -e power-key3` / `pio run -e power-key6`. Flashing from PlatformIO is
blocked on purpose (`tools/no_flash.py`).

    make test        # drain, power cut, FN and menu tests, on this computer
    make as116       # all differences from 1.16 off, for test/compare.py

`make as116` also needs `src/io/temperature_table.h`, the temperature table of 1.16. That is
original firmware data, so it is not in this repository.

Size: about 32,050 of 32,768 bytes flash (98%), 924 of 2,048 bytes RAM (45%, plus about 100 of stack).
Flash is nearly full: if a change needs room, remove a language (about 1,250 bytes each), see
`docs/planned-changes.md`.

## Layout
    src/main.c      The loop: the order in which everything runs
    src/config.h    Keypad layout and optional fixes
    src/app/        What the machine is doing, and the menus
    src/vitals/     Safety: water, heating, faults
    src/core/       Coffee, hot water, stored settings, counters
    src/io/         Everything wired to the chip
    src/display/    Display and key lights
    src/rs232/      Serial port
    docs/           Planned changes, sensor circuits, board pins
    test/           Simulator tests

| File | Job |
|---|---|
| `app/machine.*` | Start-up, standby/on, clock schedule |
| `app/buttons.*` | What a key press means: single key, FN combination, stop |
| `app/menu.*` | Teach mode, user menu, technician menu |
| `app/notice.*` | What briefly takes over the display: notices, the NO SCALE question, module texts |
| `vitals/water.*` | Tank check, automatic boiler filling |
| `vitals/heating.*`, `vitals/pid.*` | When a heater may run, and how long |
| `vitals/alarms.h` | All faults |
| `core/brew.*`, `core/tea.*` | Shots, pre-brewing, cleaning, hot water |
| `core/warmup.*` | Warm-up timer on the display (not in 1.16) |
| `core/drain.*` | Steam boiler drain (not in 1.16) |
| `core/scale.*` | Weight from a Bluetooth scale, through the IoT module (not in 1.16) |
| `core/settings.*` | EEPROM, same addresses as 1.16, plus a second copy |
| `core/statistics.*` | Counters, filter and service reminders |
| `io/board.*` | Which chip pin is connected to what |
| `io/timing.*` | 1 ms heartbeat, 0.1 s ticks |
| `io/sensors.*` | Reading the level and temperature probes, probe faults |
| `io/temperature.*` | Reading to temperature, PT1000 standard.  |
| `io/flow.*` | Flowmeter |
| `io/keypad.*` | Six keys with debounce |
| `io/outputs.*` | Pump, valves, heaters |
| `io/rtc.*` | Clock chip |
| `display/lcd.*`, `display/screen.*` | Driving the display, and what it says |
| `display/texts.*` | All texts, in Italian, French and English, listed in `texts.def` |
| `display/leds.*` | Which key lights are lit |
| `rs232/link.*` | CN8: the IoT module ([protocol](docs/link-protocol.md)), or the 1.16 echo |

## When may a heater run?
All of these must be true (`vitals/heating.c`):
1. Machine is on
2. Boiler probe has confirmed water since switching on
3. Tank not empty, no fill time-out
4. Both temperature probes are healthy: a fault in either one stops both heaters
5. Steam only: not filling for more than 30 s, and with "HALF" heating the
   coffee heater is off. So with HALF, a coffee boiler that never gets hot (tripped safety
   thermostat) also keeps the steam boiler cold, as in 1.16

## Keys
| Press | Does | When |
|---|---|---|
| 1, 2, 4, 6 | Coffee (1, 2, 4) or hot water (6) | On release, or after 0.4 s if held |
| 3 | On; when on: coffee | same |
| FN | Continuous coffee | On release |
| Any of 1 to 5 during a coffee, 6 during hot water | Stops it | At once |
| FN + 1 | Cleaning | As soon as both are down |
| FN + 2 / FN + 6 | Coffee temperature / steam temperature | same |
| FN + 4 | Scale on or off, see [IoT module and scale](#iot-module-and-scale). Pre-brewing is in the user menu | same |
| FN + 3 | Off. During a drink it only stops the drink. In standby it does nothing | same |
| FN held 2.5 s | Teach mode (machine on) | |
| FN held 5 s | Technician menu (standby) | |

(New keypad. On the original one, 3 and 6 are swapped for on/off and steam temperature.)

- FN and another key together are always the combination, in any order. Only if FN comes more than
  0.4 s after the other key, both count as separate presses.
- After a combination, letting go of FN starts nothing.
- Two drink keys together start only the first.
- A key must be down for about 0.07 s to count.
- FN stuck for more than 10 s is ignored, so the other keys keep working.

Settings: `COMBINATION_FIRST`, `COMBINATION_TIME_MS`, `TEACH_HOLD`, `TECH_MENU_HOLD`,
`DRAIN_HOLD` in `src/config.h`.

## Display
     █  92.3°C 09:00        machine on: coffee boiler and the clock (the colon blinks)
     □ 120.4°C              steam boiler

    LA MARZOCCO GS/3        standby: the name, OFF and the clock
    OFF        09:00

The box shows what the heater does right now, as the PID control switches it: `█` on,
`□` off. No boxes: heating is blocked (no water confirmed yet, tank empty, fill time-out,
a temperature probe fault). The clock shows `--:--` when it does not run.
Alarms, the shot and the warm-up timer take turns with the lower line.

During a shot with a live scale the lower line shows the weight in the cup: `Shot  23 s 18.4g`.
Short messages on the lower line: `Stopped: volume` (3 s, see below), `Scale connect` and
`Scale disconnect` (2 s). A key removes them sooner and still does its own job.

## Warming up
- The key lights come on when the coffee boiler is within 1 C of its set temperature, and stay on
  until the machine is switched off or the tank runs empty. 1.16: from 5 C below.
- If the coffee boiler was below 80 C at switching on, the lower line then counts down from 5:00
  ("Ready in 4:59") and ends with READY. Any key removes it and also does its own job. Alarms take turns with it.
- It is information only. Coffee can be made at any time, and heating does not change.

Settings: `READY_WITHIN`, `WARMUP_TIMER_S`, `WARMUP_COLD` in `src/config.h`.

## Boiler drain
| Step | You | Machine |
|---|---|---|
| 1 | Switch to standby (FN + 3) with a hot boiler, 100 C or more | Heaters off, filling off |
| 2 | Heat-proof container of at least 3 litres under the hot water spout | |
| 3 | Hold **FN + key 6** for 2.5 s (original keypad: FN + key 1, 5 s) | "Release keys" |
| 4 | Let go | Counts down 5 s. Any key cancels |
| 5 | Wait | Hot water valve opens, pump stays off. Any key stops |
| 6 | | After 180 s, or when stopped: valve closes, "Boiler drained" |
| 7 | | **Stays like this in standby: no heating, no filling** |
| 8 | Press **key 3** when you want coffee again | Fills first. Heats only when the boiler is full |

- The clock schedule can also do step 8, at its set time.
- Leave the boiler drained and unplugged for storage if you like: nothing is remembered
  that has to finish first.
- Refilling may take more than 120 s and give "Fill time-out". Switch off and on to continue.
- On the old keypad (key 6 = power) the combination is FN + key 1.
- FN + 1 with the machine **on** is still the cleaning cycle; the drain works only in standby.

**"Level probe bad" / "Heating blocked"**: after 30 s or more of draining the probe
still read "water". It is probably scaled, shorted or wet at the connector. Heating stays
blocked, also after a power cut. To clear it:
1. *By itself:* as soon as the probe has read "dry" for 1 s. The boiler must then fill
   completely before it heats.
2. *By hand, after cleaning or replacing the probe:* hold keys 2 + 5 while connecting the
   power, about 4 s. Only do this when you are sure there is water in the boiler.

A power cut during a drain can also cause this message.

Options in `src/config.h`: `BOILER_DRAIN`, `KEY_DRAIN`, `DRAIN_COUNTDOWN_S`,
`DRAIN_LIMIT_S`, `DRAIN_MIN_TEMP`.

**Check on the machine:**
- That the hot water valve opens in standby. The "machine on" output is then off, and
  its purpose is unknown; it may feed the valves.
- How much comes out, and in what time. 180 s and 3 litres are estimates.
- That the water level stays below the probe after a drain, and where the heating
  element is relative to the lowest level.

## Teach mode
With the machine **on**, hold **FN for 2.5 s**. The keys that can still be taught are lit. Press
1 to 4 (coffee) or 6 (hot water), press again when the cup is right. The dose is stored. It
closes 30 s after the last drink.

The lower line then shows what was stored, until the next drink:

| Display | Meaning |
|---|---|
| `OK  165 ticks` | Dose stored: this many flowmeter pulses. The most is 1000, then the coffee stops |
| `OK   12 s` | Hot water stored. It runs on time, not through the flowmeter |
| `No flow: 0 ticks` | The flowmeter gave no pulses. The old dose stays |
| `OK  165t   36.2g` | With a live scale: dose and weight stored |
| `Not stored` | Stopped during pre-brewing, or by the IoT module. The old dose stays |

Water used during pre-brewing is not in the number, as in 1.16.

**FN opens the user menu**; during a drink it also stops the drink, without storing the dose.

## User menu
Teach mode, then FN. The display says "Clock and more": **key 3 opens the menu, FN leaves**.
Key 1 = down, key 2 = up, FN = save and continue. For the clock and on/off times key 3 does the
same as FN. For the phone number key 3 goes to the next digit. 60 s without a key closes it.

| Setting | Range |
|---|---|
| Clock | hour, minute, day, 12 h or 24 h |
| Automatic on | time, or --:-- (key 1 at 00) for not used |
| Automatic off | same. Each works without the other |
| Stay off on | one day a week without automatic on. Only shown if automatic on is used |
| Coffee and steam temperature | same as FN + 2 and FN + 6 |
| Pre-brewing | on/off and the times per key. Only here (1.16: also FN + 4) |
| Service phone | 16 digits or spaces. Takes turns with "Service due" on the display |
| Shot timer | ON shows the seconds during a shot |
| Counters | total, keys 1 to 4, FN (continuous), hot water, drinks since the last service |

The counters can only be read here. They are kept in EEPROM, at the same addresses as in
1.16, so they carry on from the old count. A factory reset sets them to zero.

**Automatic on heats the machine with nobody there.** It fills first and all heater checks
apply, but use it together with an automatic off time.

## IoT module and scale
A module on CN8 (for example an ESP32) can show what the machine does, switch it on and off,
change the settings and the taught values, and show a text on the display. It can't start a
drink: only the keys do that. Everything is described in [docs/link-protocol.md](docs/link-protocol.md).
Without a module nothing changes.

The module can also connect a Bluetooth scale. Then:
- **Teach a key with the scale live** and at least 5 g in the cup: the key stores its volume and
  the weight at the moment you stopped it. It becomes a **scale key**: later shots stop as soon
  as that weight is passed, so the cup ends up the same. Taught without a scale, the key stores
  only its volume and stops at the volume, as now.
- **A scale key without a live scale** shows `NO SCALE,` / `CONTINUE?` and its light blinks.
  The same key again: a shot on the taught volume. Another key: the question goes and that key
  does its own job. Nothing within 10 s: the question goes.
- **Scale lost during a shot:** it carries on to the taught volume.
- **Backup:** a weight shot stops anyway at 120 % of the taught volume, for example when the cup
  isn't on the scale. The display then shows `Stopped: volume`. The module can change the 120 %.
- **FN + 4** switches the scale off and on (remembered). Off: scale keys run on their volume,
  without the question.
- On the machine a taught value only changes by teaching again, and teaching again replaces
  what the module changed for that key. The module can read and change them: the doses, hot
  water up to 30 s, the weights.

The module can't change the technician settings, and it can make only a limited number of
changes (30, then one more every 5 minutes; on or off at most every 10 s), so a faulty module
can't wear out the EEPROM or the relays. It can set the clock to internet time, to the second.

1.16 doesn't know the weights: teaching a key with 1.16 changes only its volume. Teach again
with this firmware after that.

Settings: `LINK_PROTOCOL`, `FN4_SCALE`, `WEIGHT_BACKUP_PERCENT`, `WEIGHT_BUMP`, `WEIGHT_TEACH_MIN`,
`SCALE_TIMEOUT_MS`, `NO_SCALE_QUESTION_S` in `src/config.h`.

## Technician menu
In standby, hold **FN for 5 s**. Key 1 = down, key 2 = up, key 3 = save (in the name: next
letter), **FN = save and continue**. After the last setting it closes. 60 s without a key
closes it without saving the setting on the display.

| Setting | Range |
|---|---|
| Language | Italian, French, English |
| Name | 16 characters |
| Heating | HALF (one heater at a time) or FULL |
| Tank | present / not present |
| Tea water | with / without pump |
| Probe sensitivity | LOW, MID, HIGH |
| Service cycles | 0 to 25,000 shots, 0 = no reminder |
| Temperature | C or F, converts all stored temperatures |
| C kP kI kD | coffee boiler PID, factory 8.0 0.15 10.0 |
| S kP kI kD | steam boiler PID, same. Not in 1.16 (V in Italian and French) |
| PID range | 2.0 to 20.0 C |
| Coffee offset | -10.0 to +10.0 C, changes the display only |
| Filter | 0 to 9,999 litres, 0 = no reminder |

## Probe test
Hold keys **4 + 6** while connecting the power, about 4 s. **Any key shows the other screen.**
All outputs stay off, also the heaters and pump. Cut the power to leave.

| Screen | Example | Meaning |
|---|---|---|
| 1, temperature | `Coffee 581  91.9` | Reading (0 to 885), and that in C, also if the machine is set to F |
| | `Steam  722 119.8` | `short` or `open` instead of the temperature: probe fault |
| 2, water level | `Boiler 0.35V wet` | Voltage at the chip. Low = water touches the probe |
| | `Tank   3.70V dry` | |

*The voltages are examples; the real ones have not been measured yet.* "wet" and "dry" follow
your own probe sensitivity: wet is below about 1.20 V (LOW), 1.79 V (MID) or 2.37 V (HIGH).
To test the level probes: compare a full tank with a lifted tank probe. A healthy probe
stays far from the limit in both cases.

## Other keys while connecting the power
| Keys | Action |
|---|---|
| 1 + 2 | Reset the service reminder |
| 3 + 4 | Reset the filter reminder |
| 2 + 5 | Clear "Level probe bad" |
| 1 + 3 + 5 | **Factory reset**, also sets the language to Italian |

## Differences from 1.16
Added: boiler drain, separate PID values for the steam boiler, screens for the counters (1.16
stores them, but no key combination was found that shows them), the IoT module with the scale.

In teach mode and the user menu:
- FN during a drink stops the drink. 1.16 opens the menu and lets the water run, with no key
  left to stop it.
- Automatic on and off work separately. In 1.16, leaving one empty erases the other.
- The digit on the display is saved when FN leaves the phone number. 1.16 drops it.
- 12 h: noon and later show "p". 1.16 showed 12:07 in the afternoon as "12:07a".

Changed on purpose, each with a switch in `src/config.h`:
- FN combinations work in any order, and single keys act on release (`COMBINATION_FIRST`). In 1.16
  FN + power pressed at the same moment gave coffee and hot water instead of switching off.
- The key lights come on at the set coffee temperature, not 5 C below, followed by a warm-up timer
  on the display (`READY_WITHIN`, `WARMUP_TIMER_S`).
- FN is held half as long for the menus (`TEACH_HOLD`, `TECH_MENU_HOLD`).
- FN + 4 switches the scale on and off instead of opening pre-brewing, which stays in the user
  menu (`FN4_SCALE`).
- Each boiler uses its own PID values (`SEPARATE_PID_GAINS`). The 1.16 menu always stored
  the same values for both, so nothing changes until you set them apart.
- Always in standby after a power cut (`STANDBY_AFTER_POWER_CUT`). A plug timer can no
  longer switch the machine on; the built-in clock can.
- An FN tap before the water check is finished is ignored (`IGNORE_EARLY_FN_TAP`).
- A stored steam temperature above 133 C is replaced by 120 C (`CHECK_STEAM_SETPOINT`).
- Temperatures come from the PT1000 standard instead of a table (`PT1000_FORMULA`), at most
  0.1 C different. Calibration: `docs/sensor-circuits.md`.
- Automatic on/off needs a clock that really runs (`CHECK_CLOCK_RUNS`).
- All stored settings also have a lower limit (`CHECK_ALL_SETTINGS`).
- Stopping a coffee during pre-brewing also stops the pump (`PREBREW_STOP_STOPS_PUMP`).
- Teaching a dose without flow keeps the old dose (`IGNORE_ZERO_DOSE`).
- Drinks no longer need the jumper on CN8 (`REQUIRE_RS232_ECHO`).
- Settings, doses and on/off times are stored twice (`KEEP_SETTINGS_COPY`), see below.

Also different:
- A display that stops responding cannot stop the program.
- If the chip's timer stops, the relays are no longer updated. The watchdog now restarts the
  chip after 2 s, into standby. In 1.16 a heater could stay on.
- An interrupt the program does not use, switched on by noise, is switched off again and the
  machine carries on. In 1.16 this could also leave a heater on.
- The settings (FN + 2, FN + steam key, FN + 4) and the technician menu look as in 1.16. The
  other screens are new, see [Display](#display). The letters in the name come in a different order.

Kept as in 1.16, but questionable:
- The pump keeps running if the tank empties during a shot.
- No flow gives only a warning; the pump runs up to 120 s.
- A boiler probe that wrongly reads "water" is only detected by a drain.

## Second copy of the settings
The copy sits in EEPROM at 0x200, with a check number at 0x280. If the original is damaged, it is
repaired from the copy at the next power-up, without an alarm. If the copy is damaged, it is made
again. If both are damaged, impossible values become defaults, with an alarm. The counters have
no copy.

- After 1.16 was used in between, its settings count and the copy is made again. 1.16 must have
  been switched on once; changes made only in standby are lost.
- **Changing the EEPROM with a programmer:** also set address 0x01 to `04`. Otherwise the core
  undoes your change from its copy.

## What can stop the machine, and how it recovers
Rule: a short disturbance never stops the machine.

| What | After | Stops | Recovers |
|---|---|---|---|
| Temperature probe open or shorted | 5 s without a break (`PROBE_FAULT_DELAY_S`) | Both heaters | By itself |
| Tank empty | 5 s | Heating, filling, new drinks | By itself, 2 s after refilling |
| Filling takes too long | 120 s | Heating and drinks | Switch off and on |
| Clock not running | 5 s | Automatic on/off only | By itself |
| Important stored setting impossible, and no good copy | at power-up | Automatic on, until switched on by hand | Switch on. Default value is used |
| Display setting impossible, and no good copy | at power-up | Nothing | Default value is used |
| Level probe still "water" after 30 s of draining | when the valve closes | Heating | Probe dry for 1 s, or keys 2 + 5 at power-up |
| Program or timer hangs | 2 s | Restarts in standby | Switch on |
| Power cut | | Standby | Switch on (`STANDBY_AFTER_POWER_CUT`) |

## Tests
`make test` checks what 1.16 does not have (drain, probe lock, power cut, FN tap, user menu,
damaged EEPROM, PT1000 formula) on this computer.

`make sim` builds the simulator tests in [test/sim](test/sim) (GPL-3.0, because they use simavr):
- `bench` is a virtual board that only looks at the chip's pins. Its `link`, `limits` and `lib`
  scenarios put a pretend IoT module on CN8.
- `stress` overloads either firmware and breaks its hardware, and reports every broken
  safety rule: `stress firmware.bin new|old kind seed eeprom.ee`. Results: `test/stress-results.txt`.
- `pidtest` compares the PID maths with 1.16 directly: `pidtest your-1.16.bin`.

`test/compare.py` runs 1.16 and this firmware on the bench with the same inputs and compares
all outputs every 10 ms. It needs your own 1.16 file. Build with `make as116` (all deliberate
differences off) and set `WORK` to a folder that holds `bench`, `v116.bin`, `v116swap.bin`
(key 3 version), `old.bin`, `new.bin` and `run/preset.A.ee`. Then for example
`WORK=/path python3 test/compare.py old onoff tea`.

### Results for this build
- `make test`: 80 of 80 passed.
- v0.3 (IoT module, scale): the comparison was run again on 20 old-keypad scenarios and 17 on the
  new keypad (5 fixed, 12 random). Same results as v0.2: 20 of 20, and the same 13 of 17.
  The protocol itself was tested with a simulated module (`bench` scenarios `link`, `limits`, `lib`):
  [docs/link-protocol.md](docs/link-protocol.md).
- 83 runs against 1.16, 88 minutes of machine time per firmware (37 fixed scenarios on the
  old keypad, 6 fixed and 40 random on the new one): 67 match within 0.2 s, with the same
  stored data. The other 16 are explained in `test/results.txt`: deliberate differences,
  key lights, and small timing or key-repeat differences.
- User menu: 30 of 30 random sessions stored the same settings and clock time as 1.16.
- Technician menu: 14 of 14 random sessions stored the same settings as 1.16.
- PID maths: 100,000 calls, 0 differences.
- The comparison covers the core with its deliberate differences off. The drain and the
  other changes are covered by `make test` and by separate runs of the full version.
- Not simulated: real sensors, relay contacts, electrical noise, real boilers.
