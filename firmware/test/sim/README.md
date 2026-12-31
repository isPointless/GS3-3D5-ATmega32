# Simulator tests

A virtual 3D5 board around a simulated ATmega32 ([simavr](https://github.com/buserror/simavr)).
The bench looks only at the chip's pins, never at firmware variables, so it runs this firmware and
1.16 the same way.

| File | What it does |
|---|---|
| `bench.c` | The board: keys, display, LEDs, relays, level and temperature probes, flow meter, clock chip, boiler model, CN8. Writes the outputs every 10 ms to a log. |
| `stress.c` | Overloads the firmware and breaks its hardware, and reports every broken safety rule. Results: [../stress-results.txt](../stress-results.txt). |
| `pidtest.c` | Calls the 1.16 PID routine and the C version with the same inputs. |
| `build.sh` | Fetches simavr at a fixed version and builds all three. |

## Build

    make sim            # in firmware/: both firmware builds as .bin, then ./build.sh

`build.sh` needs git, a C compiler and the avr-libc headers. It finds those next to `avr-gcc`, or in
PlatformIO's toolchain; otherwise set `AVR_INCLUDE`. simavr goes into `simavr/` here and isn't
committed.

## Run

    bench firmware.bin old|new scenario seed out.log [eeprom.ee]

`old` or `new` is the keypad: power on key 6 or on key 3. The bench writes the outputs to `out.log`
and the EEPROM at the end to `out.log.ee`. The scenarios are in `scenario()` at the end of
`bench.c`. Make a starting EEPROM with the factory reset scenario:

    ./bench ../../build/gs3core_power-key3.bin new preset 1 /tmp/p     # gives /tmp/p.ee

Scenarios that print what happens:

| Scenario | Prints |
|---|---|
| `survey`, `alarms2`, `detail` | Every new display screen, with °, █ and □ and the custom characters |
| `link` | A pretend IoT module on CN8: settings, a weight shot, the NO SCALE question, texts, clock, debug, FN + 4, the echo jumper |
| `limits` | What a module may not do: power too often, read-only settings, hot water over 30 s, the change budget, texts after a key |
| `lib` | The same module, but through the module's own library [gs3link](../../../iot-module/lib/gs3link) |

The comparison with 1.16 (`../compare.py`) and `pidtest` need your own copy of 1.16: see the firmware
README, section Tests.

## License

GPL-3.0 ([LICENSE](LICENSE)), because these programs are built together with simavr, which is GPL-3.0.
The rest of `firmware/` is MIT.
