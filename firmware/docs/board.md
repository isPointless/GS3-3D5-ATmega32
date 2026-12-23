# The Gicar 3D5 board, and problems found in firmware 1.16

Found by studying the firmware and the board. Not everything has been measured.

## Hardware map
Full pin list with comments: `src/io/board.h` and `src/io/outputs.h`.

- **Levels:** PA0 boiler, PA1 tank. **Low voltage = water.** One shared threshold:
  LOW 1.20 V, MID 1.79 V, HIGH 2.37 V (assumes AREF = 5 V).
- **Temperatures:** PA2 steam (120 C = 3.53 V), PA3 coffee (92 C = 2.84 V).
- **Outputs:** PC0 data, PC1 clock, PC2 latch into two chained chips. Chip order below is
  deduced from the code; confirm by continuity (74HC595D pin 9 to STPIC pin 2).
  - 74HC595D: key LEDs; pin 7 = coffee heater.
  - STPIC6C595 (pulls low when on; pin numbers from the TI equivalent): 5 pump, **6 brew valve**,
    11 steam heater, 12 "machine on" (purpose unknown), 13 hot water, 14 boiler fill.
- **Clock:** M41T56 on PA4/PD7. **Flowmeter:** PD6.
- **Not identified:** unmarked 20-pin chip (probably the key buffer), HC132 (maybe the probe signal).

## To measure, mains unplugged
- With the board on CN11: AREF (pin 29), PA0 (37) and PA1 (36), tank full and empty.
- With all power off: where STPIC pins 8 and 12 and 74HC595D pin 13 go.
  Pins 8 and 13 decide whether outputs are held off during start-up and flashing.

## Problems found in 1.16
| Problem | In this firmware |
|---|---|
| Boiler probe wrongly reading "water": no filling, steam heater can run dry | Same, not solved |
| Stored steam temperature is never checked | Fixed |
| Display stops responding: program freezes, heater stays as it was | Fixed |
| Both boilers use the steam boiler's PID values (its menu always stores the same for both) | Fixed |
| Pump keeps running if the tank empties during a shot | Same |
| Switches itself back on after a power cut | Fixed |
| FN tapped within 2 s of switching on, or with an empty tank: coffee can start by itself seconds later | Fixed |
| No flow: warning only, pump runs up to 120 s | Same |
| Damaged EEPROM: steam boiler can heat without limit | Fixed |
| Chip timer stopped or stray interrupt by noise: a heater can stay on | Fixed |
| Coffee safety thermostat tripped, with HALF heating (the default): steam boiler is not heated either | Same, not solved |
| FN + power not pressed FN first: coffee and hot water start, machine stays on | Fixed (`src/app/buttons.c`) |
| Broken clock with automatic on at 08:00: can switch on by itself | Fixed |
| Coffee stopped during pre-brewing: pump runs on for seconds | Fixed |
| FN in teach mode while water runs: menu opens, water runs on, no key stops it | Fixed |
| Leaving the automatic on or off time empty erases the other one too | Fixed |
| Shot timer shows T:90 from 100 s | Not applicable, new display |

1.16: every drink needs its RS232 byte echoed back, so leave the CN8 jumper in. This firmware
does not need it (`REQUIRE_RS232_ECHO`).
