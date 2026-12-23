# Sensor circuits

There is no schematic. Each statement says where it comes from.

## Temperature probes
**Where the voltages in `board.md` come from:** not from a measurement. Firmware 1.16
contains a table with one temperature for each reading of the chip's analog input, and
the voltages are that table read backwards, assuming a 5 V reference:
`volts = reading x 5 / 1024`.

**The probe: PT1000** (platinum, 1000 ohm at 0 C).
- Parts suppliers list La Marzocco E.1.005, a PT1000, for both GS3 boilers.
- The 1.16 table agrees independently: it is the official PT1000 curve, seen through the
  amplifier on the board. It follows it within 0.1 C from 0 to 152 C, which is only its own
  rounding to 0.2 C. An NTC is impossible: its voltage would curve strongly.

**How this firmware calculates** (`src/io/temperature.c`), without a table:
1. Reading to resistance, with the readings at 1000 and 1500 ohm from `src/config.h`.
2. Resistance to temperature with the standard for platinum probes, IEC 60751:
   `R = 1000 x (1 + 0.0039083 T - 0.0000005775 T^2)`, solved for T. About 3.8 ohm per degree.

Step 2 is exact. **Step 1 cannot come from a standard: it describes the amplifier on this
board.** The two readings, 104.5 and 775.4, and a load of about 62 kohm that bends the line
slightly, were fitted to the 1.16 table. They can be checked with resistors, see below.

The result is within 0.1 C of 1.16 at every reading.

| Temperature | Probe | Reading | At the chip (5 V reference) |
|---|---|---|---|
| 0 C | 1000 ohm | 104 | 0.51 V |
| 20 C | 1078 ohm | 210 | 1.02 V |
| 92 C | 1355 ohm | 581 | 2.84 V |
| 120 C | 1461 ohm | 723 | 3.53 V |
| 150 C | 1573 ohm | 873 | 4.26 V |

The large fixed amount that is subtracted rules out a plain resistor and probe in
series. The board must subtract a fixed voltage and amplify the rest, which normally
means an op-amp. *This follows from the numbers; the parts have not been identified.*

**What this explains**
- Readings below 33 or above 873 (150 C) are a probe fault: a short pulls the input
  to 0 V, a broken wire pushes it to the top.
- 10 ohm of extra resistance in a corroded connector reads about 2.6 C too hot, so the
  boiler runs that much too cold.

**To confirm, mains unplugged**
1. Unplug a probe and measure it. Expect about 1078 ohm at 20 C, both boilers.
2. **Calibrate.** Board on CN11, a known resistor instead of the probe, start the probe test
   (hold keys 4 + 6 while connecting the power). It shows the reading, no meter needed:

   | Resistor | Expected reading | At the chip | Means |
   |---|---|---|---|
   | 1.0 kohm | 104 or 105 | 0.51 V | 0 C |
   | 1.2 kohm | 374 | 1.83 V | 52 C |
   | 1.5 kohm | 775 | 3.79 V | 131 C |

   Use 0.1% resistors, or measure them: 4 ohm is 1 C. Do both inputs. If the readings
   differ, put the real ones in `src/config.h` (`COFFEE_READING_...`, `STEAM_READING_...`).
3. Photograph the parts between the probe connector and pins 34/35 to identify the
   amplifier.

## Level probes
*Based on an unconfirmed drawing by a GS3 owner, not traced on this board. The frequency is
unknown. The explanation below holds if that drawing is right.*

**How it works**
1. An oscillator switches a transistor. The shared line at the top jumps between 0 V
   and Vcc. The HC132 on the board is a Schmitt-trigger chip, so it fits as oscillator.
2. Each probe has its own branch, fed from that line through 1 Mohm.
3. **Dry:** nothing loads the branch. The pulses pass the diode and are smoothed to a
   steady voltage: at most about 3.7 V (4.5 V after the diode, divided by 1 M and 4.7 M).
4. **Water:** the probe connects the branch to ground through a capacitor and 150 kohm.
   Only about 13% of the pulse is left (150 k against 1 M), and the diode takes most of
   that. The chip sees a few tenths of a volt.
5. The capacitor keeps direct current out of the water, which limits probe corrosion.

This agrees with the firmware: low = water, with the limits (1.20 / 1.79 / 2.37 V)
between the two levels. A higher limit still accepts poorly conducting water, which is
why it is called HIGH sensitivity.

**What each fault looks like**

| Fault | Reads | Effect |
|---|---|---|
| Oscillator stops, shared line stays low | Both "water" | **Dangerous:** no filling, no tank alarm, steam heater may run dry |
| 332 ohm resistor or its supply fails | Both "water" | **Dangerous**, same |
| Oscillator stops, shared line stays high | Both "dry" | Safe: tank alarm, heaters off |
| Boiler probe wire broken | Boiler "dry" | Overfills until the 120 s limit, then alarm |
| Boiler probe shorted, or bridged by scale or moisture | Boiler "water" | **Dangerous:** no filling |

The firmware cannot see the difference between real water and the dangerous faults,
unless real water gives a clearly higher voltage than a dead circuit (0 V). That is worth
measuring: it decides whether a software check is possible. A drain function makes this
more important, because it empties the boiler on purpose.

**Without a meter:** the second screen of the probe test (keys 4 + 6 at power-up, then any key)
shows both voltages. Write down each probe wet and dry. If real water gives clearly more than
0.00 V, a software check for a dead circuit is possible.

**To measure, mains unplugged, board on CN11:** PA0 (pin 37) and PA1 (pin 36), each wet
and dry, to 0.01 V. Then trace the HC132 output to the transistor. A normal multimeter
(10 Mohm) reads slightly low here. Use an oscilloscope on the probe wire itself.

## Sources
- https://espressoparts.com/products/la-marzocco-temperature-probe-pt1000
- https://www.home-barista.com/espresso-machines/la-marzocco-gs3-temperature-probe-unconnected-message-t23800.html
- https://www.home-barista.com/espresso-machines/understanding-la-marzocco-gs3-level-detect-circuit-t60065.html

Read through search excerpts only; the forum blocks automated access.
