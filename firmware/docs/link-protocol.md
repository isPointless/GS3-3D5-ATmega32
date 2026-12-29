# Serial link to an IoT module, with a scale (draft)

**Status: implemented (firmware 0.3), tested on a computer and in a simulator only.**

The module side, in plain C: [iot-module/lib/gs3link](../../iot-module/lib/gs3link/src/gs3link.h).
A module using it: [iot-module](../../iot-module/).

A simple module (for example an ESP32) on CN8 shows what the machine does, switches it on and
off, and changes its settings. It can also connect a Bluetooth scale: a shot taught with the
scale then stops at its weight instead of at its flowmeter volume.

## What the module can and can't do

| The module can | Only on the machine |
|---|---|
| Read status, temperatures, outputs, alarms, counters | **Start a shot or hot water: only with a key** |
| Switch the machine on and off | Pump, valves, heaters, boiler filling |
| Change the settings, including the taught values behind each key | Tank empty, fill time-out, probe faults, all limits |
| Set the clock | Teaching a key (on the machine, re-teaching is the only way to change it) |
| Stop a running shot or hot water | Menus, drain, probe test |
| Report the scale: live or not, and its weight | |
| Show a text on the display, for a limited time | |
| Read raw values for debugging | |

The machine never depends on the module. Without it, or when it stops, every key works on
its flowmeter volume, as now.

## Hardware

- CN8 carries the ATmega's own serial port at **5 V logic**: pin 9 (PD0, RXD) and pin 10
  (PD1, TXD). There is no RS232 chip on the board.
- An ESP32 runs at 3.3 V: use a level shifter for both lines (for example BSS138).
- Ground: the module shares the board ground. **First check that the logic ground is isolated
  from the mains** (resistance from ATmega pin 6 to L and N, mains unplugged: must be open).
- Power the module separately until it is known what the board's 5 V regulator can supply.
- The 1.16 echo jumper on CN8 is not needed. If it is still in place the machine hears its own
  frames: it then sends nothing, and every 10 s one HELLO to see whether the jumper is still
  there. A module frame, or a HELLO that doesn't come back, ends the silence.
- The link and `REQUIRE_RS232_ECHO` exclude each other.

## Line settings

**9600 baud, 8 data bits, no parity, 1 stop bit.** Chosen for safety, not speed.

- The 11.0592 MHz crystal divides it exactly: UBRR = 71, 0.0 % error.
- A slow line tolerates long, unshielded wires and slow edges better.
- Busiest moment, during a shot: about 25 % of the line from the machine, 10 % from the module.
  Otherwise about 5 % and 10 %.
- 19200 (UBRR 35) is also exact, if ever needed. Nothing else changes.

## Frames

Every message, in both directions:

| Byte | Content |
|---|---|
| 0 | `0xA5`, start of a frame |
| 1 | LEN: number of payload bytes, 0 to 48 |
| 2 | TYPE: `0x01`-`0x7F` from the machine, `0x81`-`0xFF` from the module |
| 3 | SEQ: the sender's frame counter, +1 for every frame, wraps at 255 |
| 4 ... | Payload, LEN bytes |
| last 2 | CRC-16 over bytes 1 up to the end of the payload, low byte first |

- **CRC-16/MCRF4XX**: polynomial 0x1021 reflected (0x8408), start value 0xFFFF, no final XOR.
  This is `_crc_ccitt_update()` from avr-libc. Check value: `"123456789"` gives `0x6F91`.
- A wrong CRC or length: the frame is dropped, the receiver looks for the next `0xA5`.
  The machine counts these errors in STATUS.
- Numbers of more than one byte are little-endian (low byte first).
- Later versions only add fields at the end of a payload. A receiver ignores bytes it doesn't
  know, and unknown TYPEs. HELLO carries the protocol version.

## Timing

| Frame | From | When | Rate |
|---|---|---|---|
| HELLO | machine | at power-up, and on request | once |
| STATUS | machine | always | every 1 s; every 0.2 s while a drink runs; at once after a change of state, output or alarm |
| EVENT | machine | when something happens | at once |
| ACK | machine | answer to COMMAND, SET, GET, CLOCK, TEXT | within 50 ms |
| VALUES, COUNTERS, RAW, MEMORY | machine | answer to GET or DEBUG | within 50 ms |
| MODULE | module | always | every 0.1 s |
| COMMAND, SET, GET, CLOCK, DEBUG, TEXT | module | when needed | |

- **Module present:** a MODULE frame in the last 0.5 s.
- **Scale live:** the last MODULE frame says so, and it is at most 0.5 s old. A module that
  stops talking therefore also means "no scale".
- `time_ms` is the machine's millisecond counter. It wraps every 65.5 s, so use it for
  differences only.

## Messages from the machine

### HELLO `0x01`
| Offset | Type | Content |
|---|---|---|
| 0 | u8 | Protocol version, 1 |
| 1 | u8 | Firmware major version |
| 2 | u8 | Firmware minor version |
| 3 | u8 | Power key: 3 or 6 |
| 4 | u8 | Features: bit 0 weight stop, bit 1 separate steam PID values |

### STATUS `0x02` (37 bytes)
| Offset | Type | Content |
|---|---|---|
| 0 | u16 | time_ms |
| 2 | u8 | Machine state: 1 starting, 2 probe test, 3 reset done, 4 standby, 5 filling, 6 ready |
| 3 | u8 | Flags: bit 0 module present, bit 1 scale live, bit 2 unit is °F, bit 3 clock runs, bit 4 boiler probe wet, bit 5 tank probe wet, bit 6 heating blocked, bit 7 menu or teach mode open |
| 4 | u8 | Brew phase: 4 disabled, 6 idle, 7 pre-brewing, 8 pouring, 9 waiting for FN release, 10/11 cleaning |
| 5 | u8 | Bit 0 hot water running, bit 1 warm-up timer shown, bit 2 "NO SCALE" question shown, bit 3 scale switched on (FN + 4), bits 4-7 drain phase (0 = none) |
| 6 | u16 | Coffee temperature, 0.1 degree (unit: flags bit 2), without the display offset |
| 8 | u16 | Steam temperature |
| 10 | u16 | Coffee set temperature |
| 12 | u16 | Steam set temperature |
| 14 | u8 | Coffee heater PID output in this 2 s window, 0-100 % |
| 15 | u8 | Steam heater PID output, 0-100 % |
| 16 | u8 | Outputs: bit 0 coffee heater, 1 steam heater, 2 pump, 3 brew valve, 4 tea valve, 5 fill valve, 6 "machine on" relay |
| 17 | u8 | Key lights lit: bit 0 key 1 ... bit 4 FN (key 5), bit 5 key 6 |
| 18 | u16 | Alarms, the bits of `vitals/alarms.h` |
| 20 | u8 | Seconds of the current or last shot |
| 21 | u16 | Flowmeter pulses of the current or last shot |
| 23 | u8 | Shot stops at: 0 volume, 1 weight, 2 volume because the scale was lost |
| 24 | s16 | Weight in the cup this shot, 0.1 g (0 without a scale) |
| 26 | u16 | Weight target of this shot, 0.1 g (0 = none) |
| 28 | u16 | Warm-up seconds left, 0 = none |
| 30 | u8 | Clock hour, 31 minute, 32 weekday (1-7) |
| 33 | u8 | Number of EVENTs sent, wraps. A jump means events were lost |
| 34 | u8 | Frames received with errors, wraps |
| 35 | u8 | Why the last shot ended: the reasons of EVENT 3, 0 = no shot yet |
| 36 | u8 | Module text on the display: 0 none, 1 taking turns, 2 whole display (also 0 while a machine screen hides it) |

### EVENT `0x03` (8 bytes)
| Offset | Type | Content |
|---|---|---|
| 0 | u16 | time_ms |
| 2 | u8 | Code |
| 3 | u8 | Argument |
| 4 | u16 | Value |
| 6 | u16 | Second value |

| Code | Event | Argument | Value | Second value |
|---|---|---|---|---|
| 1 | Key pressed | key 1-6 (5 = FN) | | |
| 2 | Shot started | key | 0 stops at volume, 1 at weight | weight target, 0.1 g |
| 3 | Shot ended | reason, see below | pulses | weight in the cup at the stop, 0.1 g |
| 4 | Scale lost during a shot: now stops at volume | key | pulses so far | weight so far |
| 5 | "NO SCALE" question shown | key | | |
| 6 | "NO SCALE" question gone | key | 0 cancelled, 1 continued on volume | |
| 7 | Hot water started / 8 ended | | seconds | |
| 9 | Machine on / 10 off | 0 key, 1 schedule, 2 module, 3 power-up | | |
| 11 | Alarm on / 12 alarm off | bit number | | |
| 13 | Setting changed on the machine (teach mode, menu) | setting id | new value | |
| 14 | Drain phase changed | phase | | |
| 15 | Module text gone | 1 time up, 2 key, 3 replaced by a new TEXT, 4 removed by the module, 5 power cut | | |

Shot ended reasons: 1 volume reached, 2 weight reached, 3 key, 4 stop from the module,
5 120 s limit, 6 machine switched off, 7 stopped during pre-brewing, 8 **volume backup
reached in a weight shot: the weight was not reached** (also shown on the display),
9 fill time-out.

The module sees the scale itself, so it can tell the final weight in the cup after the
last drops; the machine doesn't need to.

### ACK `0x04` (4 bytes)
| Offset | Type | Content |
|---|---|---|
| 0 | u8 | SEQ of the module's frame this answers |
| 1 | u8 | Its TYPE |
| 2 | u8 | Result: 0 done, 1 refused, 2 value out of range, 3 unknown, 4 wrong length, 5 busy, try later, 6 done, but changed to fit (TEXT) |
| 3 | u8 | Reason: 1 machine off, 3 menu open, 4 drink running, 5 drain, 6 not allowed over the link, 7 too many changes or too soon (see [Limits](#limits-for-the-module)), 8 a key removed the last text less than 10 s ago. 2 is not used |

### VALUES `0x05` (answer to GET settings)
Payload: repeated `u8 id, u16 value`, at most 16 per frame. All settings take three frames.

### COUNTERS `0x06` (answer to GET counters)
| Offset | Type | Content |
|---|---|---|
| 0 | u32 | Coffees in total |
| 4 | u16 × 5 | Per key 1-4 and FN (continuous) |
| 14 | u16 | Hot water |
| 16 | u32 | Coffees since the last service |
| 20 | u16 | Litres since the last filter change |

### RAW `0x07` (answer to DEBUG 1, 33 bytes)
The values as the chip sees them, before any interpretation.

| Offset | Type | Content |
|---|---|---|
| 0 | u16 | time_ms |
| 2 | u16 | Boiler level probe, reading 0-1023 (= 0-5 V), averaged as the firmware uses it |
| 4 | u16 | Tank level probe, 0-1023 |
| 6 | u16 | Steam temperature probe, reading 0-885 |
| 8 | u16 | Coffee temperature probe, 0-885 |
| 10 | u16 | Steam temperature from it, 0.1 °C (always °C) |
| 12 | u16 | Coffee temperature from it, 0.1 °C |
| 14 | u16 | Flowmeter pulses since power-up, wraps |
| 16 | u8 | Keys as read now, before debouncing: bit 0 key 1 ... bit 5 key 6 |
| 17 | u8 | Relay byte as sent to the STPIC6C595 |
| 18 | u8 | Byte as sent to the 74HC595D: key lights (0 = lit) and bit 7 coffee heater |
| 19 | u8 × 7 | Clock chip registers 0-6, as read (BCD, with the stop bit) |
| 26 | u8 | Cause of the last restart: bit 0 power-on, 1 reset pin, 2 brown-out, 3 watchdog |
| 27 | u8 | Stored machine state (EEPROM 0x01) |
| 28 | u8 | Drain lock byte (EEPROM 0x3F0) |
| 29 | u16 | Longest main loop since the last DEBUG 1, ms |
| 31 | u16 | Stack never used since power-up, bytes |

### MEMORY `0x08` (answer to DEBUG 2)
| Offset | Type | Content |
|---|---|---|
| 0 | u16 | Start address |
| 2 | u8 × n | EEPROM bytes, n = the requested length (at most 32) |

## Messages from the module

### MODULE `0x81` (3 bytes, every 0.1 s, always)
| Offset | Type | Content |
|---|---|---|
| 0 | u8 | Bit 0: **scale live** (connected and sending fresh readings). Bit 1: the scale says the reading is stable |
| 1 | s16 | Weight as the scale reads it, 0.1 g, can be negative. Only meaningful when the scale is live |

- The module clears "scale live" as soon as its scale disconnects, or has sent nothing new for
  0.5 s.
- No tare needed: the machine works with the difference from the start of the shot.

### COMMAND `0x82` (1 byte)
| Code | Command |
|---|---|
| 1 | Switch on (as the power key). **Heats with nobody there**, as the automatic on time does |
| 2 | Switch off (as FN + power) |
| 3 | Stop the running shot or hot water. Always allowed |
| 4 | Reset the filter reminder |
| 5 | Reset the service reminder |
| 6 | Send HELLO |

There is no command to start a drink.

### SET `0x83` (3 bytes): `u8 id, u16 value`
- The same limits as the menus. A value outside them is refused, not changed to fit.
- Stored only when it differs from the stored value.
- While a drink runs: "busy". Writing the settings memory stops the main loop briefly.

### GET `0x84` (1 byte): 1 settings (VALUES), 2 counters (COUNTERS), 3 HELLO

### CLOCK `0x85` (3 or 4 bytes): hour 0-23, minute 0-59, weekday 1-7, seconds 0-59
Without the seconds byte the seconds keep running, as in the user menu. With it the clock can
follow internet time to the second. Setting the clock can trigger the automatic on and off times.
It writes the clock chip, not the EEPROM, so it doesn't count toward the limits.
Also restarts a clock chip that had stopped, as the user menu does.

### DEBUG `0x86`
| Payload | Answer |
|---|---|
| `01` | RAW |
| `02`, u16 address, u8 length (1-32) | MEMORY: EEPROM bytes from that address |

Read only: DEBUG never changes anything. It is answered in every machine state, also in
standby, the menus and the probe test.

### TEXT `0x87`: a message on the display
| Offset | Type | Content |
|---|---|---|
| 0 | u8 | How: 1 **taking turns** with the normal lower line, like an alarm; 2 **whole display**, both lines; 0 remove the current text |
| 1 | u16 | How long, seconds |
| 3 | u8 × n | The text, 1-32 characters. Taking turns: the first 16 on the lower line. Whole display: 1-16 on the upper line, 17-32 on the lower line |

See "Text from the module" below for how the machine shows and limits it.

### Setting ids
Temperatures in 0.1 of the machine's unit, times in 0.1 s, unless noted.

| Id | Setting | Id | Setting |
|---|---|---|---|
| 1 | Coffee set temperature | 18-20 | Coffee kP ×10, kI ×100, kD ×10 (read only) |
| 2 | Steam set temperature | 21-23 | Steam kP, kI, kD (read only) |
| 3 | Pre-brewing 0/1 | 24 | PID range (read only) |
| 4-7 | Pre-brew on time, keys 1-4 | 25 | Coffee display offset, 100 = 0.0 (read only) |
| 8-11 | Pre-brew off time, keys 1-4 | 26 | Shot timer 0/1 |
| | | 27-30 | Automatic on hour, minute, off hour, minute (hour 24 = not used) |
| | | 31 | Day off: 0 none, 1-7 |
| | | 32 | Clock 24 h / 12 h |

**Taught values** (on the machine only by teaching; the module may read and change them):

| Id | Value |
|---|---|
| 12-15 | Volume of keys 1-4, flowmeter pulses, 1-1000 |
| 16 | Volume of FN (continuous): the most it runs, pulses, 1-1000 |
| 17 | Hot water time, seconds. At most 30 from the module (teaching allows up to 200) |
| 33-36 | Weight of keys 1-4, 0.1 g: the weight at which the valve closes. 0 = this key stops at volume. Otherwise 5.0-150.0 g |

**Scale settings:**

| Id | Value |
|---|---|
| 38 | Volume backup in a weight shot, % of the taught volume, 100-200. Default 120. **Only over the link**, there is no menu for it |
| 39 | Scale switched on 0/1. The same as FN + 4 on the machine |

Read only over the link (technician settings): 18-25 above, and 40 unit, 41 heating HALF/FULL,
42 tank present, 43 hot water with pump, 44 probe sensitivity, 45 service cycles ×100,
46 filter litres, 47 language.

A new teach of a key on the machine replaces its volume and its weight (or none, see below),
whatever the module had set. A shot only ever starts with a key, with someone at the machine,
and stops after 120 s at the latest.

### Limits for the module
So that a faulty or hostile module can't wear out the EEPROM (100,000 writes per byte) or the
relays:
- **30 changes**, plus one more every 5 minutes, up to 30 again. A SET that changes a stored value
  counts, as do switching on or off and resetting the filter or service reminder. Writing the
  value that is already stored is free.
- **Switching on or off at most once per 10 s.**
- Beyond that the answer is "busy", reason 7. The count is kept in RAM and starts at 30 at
  every power-up.

A module that tries non-stop could wear out one EEPROM byte in about a year (288 changes a
day); normal use, a few changes a day, takes far longer than the machine will live.

## Stopping at a weight

### The idea
A key has two taught values: its **volume** (flowmeter pulses, always taught) and, if it was
taught with a scale, its **weight**. The weight is the weight in the cup at the moment the
valve closed. Later shots close the valve as soon as that weight is passed. The drops that
follow are the same every time, so the cup ends up the same as the taught one, without any
correction.

### Teaching
| While teaching the key | Stored |
|---|---|
| Scale live, 5.0 g or more in the cup at the stop | Volume **and** weight. The key becomes a scale key |
| No scale live, scale switched off, or under 5.0 g in the cup | Volume, and **the weight is cleared**. The key stays a volume key |

Both are stored at the moment the shot is stopped. After a taught shot the display shows
`OK  165t  36.2g`, or `OK  165 ticks` without a weight.

### Pressing a key
| Key | Scale | What happens |
|---|---|---|
| Volume key (weight 0) | any | Volume shot, exactly as now. With a live scale the weight is only shown, it never stops the shot |
| Scale key | live | **Weight shot** |
| Scale key | switched on, not live | The display asks `NO SCALE,` / `CONTINUE?` and that key's light blinks. Nothing runs |
| Scale key | switched off (FN + 4) | Volume shot, without a question |

The question:
- **The same key again** within 10 s: a volume shot on the taught volume.
- **Any other key:** the question goes, and that key does its own job.
- **10 s without a key:** the question goes. Nothing runs.
- If the scale becomes live while the question is shown, the question stays; the same key then
  starts a weight shot.

FN (continuous) and hot water have no weight. They work as now.

### Switching the scale on and off: FN + 4
- FN + 4 switches between **scale on** and **scale off**, with the machine on, no drink running
  and no menu open, like the other FN combinations. It is remembered, also after a power cut.
- The display shows `Scale connect` or `Scale disconnect` for 2 s, then the normal screen.
- Scale off: the machine ignores the scale, even if the module says it is live. Scale keys run
  on their volume without a question. The module sees bit 3 of STATUS byte 5 and disconnects the
  scale; with scale on it connects again.
- **Pre-brewing moves off FN + 4.** It stays in the user menu (teach mode, FN, key 3), where it
  already is, next to the temperatures. This is for every build, with or without a module.

### During a weight shot
- **Weight in the cup** = scale reading now − scale reading at the start of the shot.
- **Bumps don't count:** a change of more than 2.0 g between two readings is not coffee (coffee
  runs at most about 0.5 g per 0.1 s). A cup put down, lifted or knocked moves the starting
  point along with it, and the weight in the cup stays the same.
- **Stop** as soon as the weight in the cup reaches the taught weight.
- **Volume backup:** the shot stops anyway at 120 % of the taught volume (setting 38), for
  example when the cup isn't on the scale. Then the lower line shows `Stopped: volume` for 3 s
  (a key removes it sooner), and EVENT 3 has reason 8, so you know the weight did not stop it.
- **Scale lost** (not live any more, or no MODULE frame for 0.5 s): the shot carries on on
  the taught volume. If more than that has already run, it stops at once. EVENT 4.
- A key on the machine, COMMAND 3, switching off and the 120 s limit stop it, as always.
  COMMAND 3 during teaching stores nothing: the display says `Not stored`.
  Pre-brewing works as now; its water counts toward the weight.

### When the weight is saved
| When | What |
|---|---|
| A taught shot is stopped, with a scale | Volume and weight of that key |
| A taught shot is stopped, without a scale | Volume of that key; its weight becomes 0 |
| SET 12-17, 33-36, 38 or 39 from the module | That value (within the [limits](#limits-for-the-module)) |
| FN + 4 | Scale on or off |
| Factory reset (keys 1 + 3 + 5) | All weights 0 (every key stops at volume), backup 120 %, scale on |

Nothing is written during or after a normal shot. The settings memory is written only when you
teach or change something.

### Where it is kept
EEPROM 0x300-0x30A. 1.16 doesn't use this area (in every simulation it only wrote
0x01-0x67 and 0x72-0x8C), so the weights stay put when you switch to 1.16 and back.

| Address | Content |
|---|---|
| 0x300 | 4 × u16, weights keys 1-4, 0.1 g |
| 0x308 | u8, scale on (1) or off (0) |
| 0x309 | u8, volume backup, % |
| 0x30A | u8, check byte |

A wrong check byte sets all weights to 0, backup 120 % and scale on, without an alarm: every
key then stops at volume, as now. No second copy is needed for that reason.

1.16 doesn't know the weights: teaching a key with 1.16 changes only its volume, and the old
weight stays. After teaching with 1.16, teach again with this firmware.

### On the display
- Weight shot, or any shot with a scale live: lower line `Shot  23 s 18.4g`
  (without the shot timer: `Shot      18.4g`).
- Volume backup reached: `Stopped: volume` on the lower line.
- FN + 4: `Scale connect` / `Scale disconnect` for 2 s.
- The question: `NO SCALE,` / `CONTINUE?`, in Italian `SENZA BILANCIA,` / `CONTINUARE?`, in French
  `PAS DE BALANCE,` / `CONTINUER ?`.

## Text from the module

The module sends a text once, with how and how long to show it. The machine shows it; it
never affects the machine itself. Everything keeps running underneath: heating, filling,
shots, alarms, the clock schedule.

**Shown**
- **Taking turns (1):** on the lower line, every 1.6 s in turn with the normal lower line, as
  an alarm. The upper line stays normal.
- **Whole display (2):** both lines show the text. The normal screen is hidden while it lasts.
- Shown in standby and with the machine on.

**Removed**
- When its time is up.
- **Any key:** the text goes. If a drink is running, the key also stops it, as always: a stop
  on the machine always works. Otherwise the key only removes the text and does nothing else,
  because with the whole display covered you can't see what it would do.
- A new TEXT replaces it. TEXT with "how" 0 removes it. A power cut removes it (it is never stored).
- **After a key removed it**, a new TEXT is refused for 10 s (ACK refused, reason 8), so a
  module can't put it straight back.
- Each time: EVENT 15 with the reason.

**The machine always comes first**
- A machine alarm (tank empty, fill time-out, probe fault, ...) always gets its turn on the
  lower line, also over a whole-display text.
- These screens hide the text completely while they are on: start-up, menus and teach mode,
  drain, probe test, factory reset, the `NO SCALE` question, `Stopped: volume`,
  `Scale connect` / `disconnect`. The text's time keeps running meanwhile.

**Limits: the machine changes the text to fit** (it refuses it only in the 10 s above)

| What | Limit |
|---|---|
| Time, taking turns | 1 s to 10 minutes |
| Time, whole display | 1 s to 30 s, because it hides the temperatures |
| Text | at most 32 characters; longer is cut off |
| Characters | 32-126 and 0xDF (°). Anything else becomes a space. On this display `\` shows as ¥ and `~` as an arrow |
| "How" unknown | treated as 1, taking turns |

The ACK says 6 "done, but changed to fit" when anything had to change.

## Where it is in the firmware

| File | Change |
|---|---|
| `config.h` | `LINK_PROTOCOL`, `LINK_BAUD` 9600, `WEIGHT_BACKUP_PERCENT` 120 (the default of setting 38), `WEIGHT_BUMP` 20 (2.0 g), `WEIGHT_TEACH_MIN` 50 (5.0 g), `SCALE_TIMEOUT` 0.5 s, `NO_SCALE_QUESTION` 10 s. `LINK_PROTOCOL` and `REQUIRE_RS232_ECHO` can't both be on |
| `core/settings.*` | New `weights_t`: 4 weights, scale on/off, backup % and a check byte at 0x300. Load, check, save one field, factory reset |
| new `core/scale.*` | Scale live and its weight, from the MODULE frames, with the 0.5 s timeout. Per shot: starting point, bumps, weight in the cup, "reached", "scale lost" |
| `core/brew.c` | `start_shot()` chooses volume or weight. A weight shot gets the backup percentage (setting 38) of the volume as flowmeter target. `brew_update()` stops at the weight, or falls back to volume (pulses left = volume − pulses run). Teaching stores the weight, or clears it |
| `app/buttons.c` | FN + 4 switches the scale on and off. A key with a module text on the display only removes it (and stops a running drink, as always). The "NO SCALE" question: a scale key without a live scale asks first; the same key within 10 s starts a volume shot |
| `app/menu.c`, `app/menu.h` | FN + 4 no longer opens pre-brewing; it stays in the user menu |
| `rs232/link.*` | The protocol: receiving and sending in interrupts with buffers, frames, CRC, all messages. Replaces the 1.16 echo when `LINK_PROTOCOL` is on |
| `io/flow.*` | Pulses of the current shot, and since power-up |
| `io/timing.c` | The guard against stray interrupts must leave the serial interrupts on |
| `io/board.c` | Pull-up on PD0, so an empty CN8 doesn't pick up noise |
| `main.c` | Keep the restart cause (MCUCSR); measure the longest loop; fill the free stack with a pattern at start-up, for RAW |
| `app/machine.c` | Switch on and off from the link: the same functions the keys use |
| `display/screen.c`, `display/leds.c`, `display/texts.*` | Weight on the shot line, after teaching, `Stopped: volume`, `Scale connect` / `disconnect`, the question and its blinking key, the module text with its limits and priority |
| `README.md` | Keys table: FN + 4 is the scale; pre-brewing in the user menu. Listed as a difference from 1.16 |
| `test/host/control_test.c` | See below. The existing FN + 4 test (pre-brewing) changes to the scale |

It takes about 6.5 KB of flash and 400 bytes of RAM (receive and send buffers 192). To make room
the texts are packed (`display/texts.def`), which saved 1.25 KB. Firmware 0.3: 32,048 of 32,768
bytes flash (720 free), 924 bytes of RAM plus at most about 100 of stack.

Measured in the simulator: the link code takes about 3.5 % of the processor (mostly checking
every 10 ms whether STATUS must go out). The main loop takes 0.19 ms on average and at most
3.7 ms during a shot (2.6 ms without the link). A module flooding the machine with frames
changes neither noticeably.

With `LINK_PROTOCOL 0` the weights are not kept in the EEPROM at all, so that build leaves the
EEPROM exactly as 1.16 does (`make as116` uses this).

**Tests to add** (`make test`, on the computer):
- volume key, with or without a live scale: exactly the current volume shot
- FN + 4: scale on and off, remembered after a power cut; with scale off a scale key runs on
  volume without a question; pre-brewing still reachable in the user menu
- teaching with a scale: volume and weight stored; without a scale: weight cleared
- weight shot: stops when the taught weight is passed, not at the volume
- scale key without a scale: nothing runs; same key again: volume shot; other key: question
  gone and that key works; 10 s: question gone
- scale lost halfway: stops at the taught volume; lost after it: stops at once
- cup put down or lifted during a shot: the weight in the cup doesn't jump, the shot doesn't stop
- the 120 % backup stops a shot whose weight never rises, with reason 8 and `Stopped: volume`;
  setting 38 changes the percentage
- the keys, COMMAND 3, switching off and 120 s stop a weight shot
- module text: both ways of showing, its time, clamped time and characters, ACK 6; a key
  removes it and does nothing else, but stops a running drink; machine alarms still get their
  turn; menus and the other machine screens hide it
- SET during a drink: "busy"; DEBUG answers and changes nothing; wrong check byte at 0x300:
  all weights 0, no alarm
