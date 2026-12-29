# Planned changes

Built, see `README.md`: boiler drain, separate PID values, standby after a power cut,
early FN tap ignored, technician menu, probe test, three languages,
user menu (clock, automatic on/off, phone, shot timer, counters), level probes in the
probe test, flowmeter pulses on the display after teaching.

## Still open
- Pump keeps running if the tank empties during a shot.
- No flow: warning only, pump runs up to 120 s.
- Boiler probe wrongly reading "water": only detected by a drain. See
  `sensor-circuits.md`: one fault can cause this on both probes at once.
- A temperature probe that reads too cold, but still a possible value, keeps its heater on.
  Only the separate safety thermostat on the boiler stops it (check that it works).

## Decided by the owner
- No alarm for "heater on, but no temperature rise": a tripped safety thermostat looks the same,
  and must cost one boiler, not the whole machine.
- After a restart by the watchdog the machine stays in standby. It must not switch on unattended.
- No RS232 jumper needed, and a second copy of the settings: built.
- Coffee safety thermostat tripped, with HALF heating: steam stays cold too, as in 1.16. This is fine.
- Keys: FN combinations in any order within 0.4 s, single keys on release, stopping on the press,
  FN + power during a drink only stops the drink: built.
- **Flash is nearly full** (v0.3: 32,048 of 32,768 bytes, 720 free). When a change needs more room,
  the best option is to **remove languages**: each language takes about 1,250 bytes, and with one
  language per build about 3 KB is free. Then make one release per language (Spanish could be
  added that way). Not chosen, because weaker: compiler size options (`-mcall-prologues -mrelax`,
  about 1.2 KB), and a language pack sent by the IoT module (no room for it in EEPROM or RAM,
  and writing flash from the running program risks the program itself).
