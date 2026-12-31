# New firmware for the La Marzocco GS3 AV (pre-IoT)

Replacement firmware for the control board of the older La Marzocco **GS3 AV**: the version with
buttons, a small two-line display and a Gicar **3D5** board. It does what the original firmware
1.16 does, fixes some of its problems and adds a few things.

> [!CAUTION]
> **This work can kill you.** A GS3 contains mains voltage, boiling water and steam under pressure.
> Pull the mains plug before you open it. If you are not sure what you are doing, don't do it.
>
> Everything you do based on these instructions or this firmware is **at your own risk**. There is
> no warranty, and the authors accept no liability for injury, damage or loss of any kind.

**There is no way back without a copy of the original firmware.** Installing erases it, and the chip
is locked, so you can't make a backup first. The original isn't in this repository, because it
isn't ours to share.

## What you get
- Reliable buttons: FN combinations work in any order
- Always in standby after a power cut
- Warm-up timer on the display
- Steam boiler drain function
- Separate PID temperature control settings for each boiler
- After teaching a dose, the display shows the flowmeter count: `OK  165 ticks`
- Test screens for the temperature and water level probes
- A second copy of your settings, which repairs damage
- A connection for an IoT module (for example an ESP32): switch on and off, settings, messages,
  and a Bluetooth scale that stops shots by weight. The module itself: [iot-module](iot-module/)

All buttons and menus: [the manual](firmware/README.md).

## Is this for my machine?
All of these must be true:
- [ ] It is a GS3 **AV** (buttons), not an MP (paddle).
- [ ] The control board says **3D5**, and the big square chip says **ATmega32**. (on the bottom)
- [ ] The sticker on the chip starts with `3D5LUFAM`. (`3D5LUPAD` is the paddle version: stop.)

Then pick your file from the [releases page](../../releases):

| Your keypad | File |
|---|---|
| **Newer:** power symbol on the 3rd button | `gs3-v0.2-power-key3.hex` |
| **Original:** power on the 6th button (hot water) | `gs3-v0.2-power-key6.hex` |

Newer button stickers can be bought from La Marzocco or found on AliExpress 

## How it works
The GS3 chip has no USB. So we use a cheap Arduino Nano as a messenger:

```
computer --USB--> Nano --5 wires--> GS3 board <--9 V-- power adapter
```

1. The Nano gets a small program that turns it into a programmer.
2. The Nano passes the new firmware on to the GS3 board.

**You need**
- An Arduino Nano and its USB cable
- 5 jumper wires from the Nano, and 2 wires for the power
- A **9 V DC** adapter or bench supply (up to 12 V is fine)
- A multimeter
- A computer with [VS Code](https://code.visualstudio.com) and its
  [PlatformIO](https://platformio.org/install/ide?install=vscode) extension
- [avrdude](https://github.com/avrdudes/avrdude), the program that does the writing:

| Computer | Install avrdude |
|---|---|
| Mac | `brew install avrdude` (needs [Homebrew](https://brew.sh)) |
| Linux | `sudo apt install avrdude` |
| Windows | Download it from its [releases page](https://github.com/avrdudes/avrdude/releases) |

Get this repository too: green **Code** button, **Download ZIP**, unpack.

## Step 1: turn the Nano into a programmer
Do this with **only the USB cable** connected to the Nano.

1. In VS Code, open the folder `programmer`.
2. Click the **→** (Upload) in the bar at the bottom.
3. Wait for `SUCCESS`.

"Not in sync"? Your Nano is an older type. Open a PlatformIO terminal and run
`pio run -e nano-old-bootloader -t upload`.

## Step 2: write down your settings
Switch the machine on and write down your temperatures and other settings. They will probably
survive, but that has not been proven.

## Step 3: connect the wires
> [!CAUTION]
> **Pull the mains plug out of the wall**, and let the machine cool down. The plug stays out until
> step 6. The board gets its power from the 9 V adapter only.

On the GS3 board you need two connectors:
- **CN9**, marked "OBP": 10 pins in two rows. The data goes here.
- **CN11**, marked "ATE": the 9 V goes here.

```
          CN9 (OBP)
        +-----+-----+
 MOSI   |  1  |  2  |  5 V: leave empty!
 empty  |  3  |  4  |  GND
 RESET  |  5  |  6  |  GND
 SCK    |  7  |  8  |  GND
 MISO   |  9  | 10  |  GND
        +-----+-----+
```

**Which side is pin 1?** Set the multimeter to beep. Pins 4, 6, 8 and 10 are all ground, so they
beep with each other. The fifth pin in that row, the one that does not beep, is pin 2. Pin 1 is
next to it.

| From | To |
|---|---|
| Nano **D11** | CN9 pin **1** (MOSI) |
| Nano **D12** | CN9 pin **9** (MISO) |
| Nano **D13** | CN9 pin **7** (SCK) |
| Nano **D10** | CN9 pin **5** (RESET) |
| Nano **GND** | CN9 pin **4** (GND) |
| Adapter **+ (9 V)** | CN11 pin marked **+**, at the end near the relays |
| Adapter **- (GND)** | CN9 pin **6** (GND) |

**The trick:** the Nano can't power this board. With the Nano's 5 V, the board only half wakes up
and the chip does not answer. With 9 V on CN11, the board makes its own clean 5 V.

Check before switching on the adapter:
- [ ] The mains plug is out.
- [ ] **Nothing is connected to the Nano's 5 V pin.**
- [ ] + and - of the adapter are the right way round. Measure it. Swapping them can destroy the board.

Now switch on the adapter and plug in the Nano.

## Step 4: say hello to the chip
This only reads. Nothing is changed yet.

**Find the name of your Nano's port.** In VS Code: PlatformIO icon, **Devices**. It looks like
`/dev/cu.usbserial-1420` (Mac), `/dev/ttyUSB0` (Linux) or `COM3` (Windows).

Open a terminal and type this, with **your** port:

```
avrdude -c stk500v1 -b 19200 -P /dev/cu.usbserial-1420 -p m32
```

Good: it finds the ATmega32, with signature `1E 95 02` (also written `0x1e9502`).
Anything else: **stop**, and look at [Problems](#problems).

## Step 5: install the firmware
> [!WARNING]
> This is the point of no return: it erases the original firmware.

Go to the folder with the downloaded file (`cd Downloads`) and run this, with **your** port and
**your** file:

```
avrdude -c stk500v1 -b 19200 -P /dev/cu.usbserial-1420 -p m32 -U flash:w:gs3-v0.2-power-key3.hex:i
```

It takes a minute or two. Leave everything alone until it says that all bytes are **verified**.
If it stops halfway, nothing is lost: just run the same command again.

> [!CAUTION]
> Never add anything with `fuse` or `lock` from other guides on the internet. A wrong value there
> can make the chip unreachable.

## Step 6: test before you trust it
**A. Still without mains.** Unplug the Nano and connect the display. Leave the 9 V on.
1. Switch the 9 V off and on. The display shows `GS3 C-core`, then standby.
2. Look through the settings. Did the display say `Dati ripristin.!` or `Settings reset!`? Then
   some settings were lost and replaced by defaults. To change the language, hold FN for 5 s.
3. "Probe bad" messages are normal if the probes aren't connected.

**B. Remove all the wires and the adapter**, put the machine back together, and only then plug it in.

**C. The first time on mains, stay next to the machine**, with your hand near the plug.
1. Fill the water tank and switch on. It should first fill the boiler, and only then heat.
2. Watch the temperatures. They should rise calmly and stop at your set temperatures.
3. Test every button, the hot water and the automatic stop of a coffee.

**Pull the plug at once** if the temperature keeps rising past its setting, the pump does not stop,
or something else looks wrong. Do not leave the machine alone until you trust it.

## Problems
| What you see | What to try |
|---|---|
| Signature is `00 00 00` | Is there 9 V on CN11? Is the Nano's 5 V pin empty? Is pin 1 really pin 1? |
| Signature is something else, or changes | Loose wire, or swapped D11 and D12 |
| "Not in sync" in step 4 | Wrong port, or step 1 did not work. If it stays: a 10 µF capacitor on the Nano, + to RST and - to GND. Remove it to repeat step 1 |
| "Can't open device" / "port busy" | Close the serial monitor in VS Code. Check the port name |
| "Verification error" | Shorter wires, check the 9 V, run step 5 again |
| The display stays dark | Is the display cable connected? Is the adapter on? |

**Going back to the original:** the same command as in step 5, with your own copy of the original
`.hex` file. Your settings stay in the same place.

## Build it yourself
You only need this if you want to change something. In VS Code, open the folder `firmware` and click
**✓** (Build). This makes the version for the newer keypad, in
`firmware/.pio/build/power-key3/firmware.hex`. For the original keypad: `pio run -e power-key6`.
Install the file as in step 5. The Upload button is blocked on purpose in this project.

Most things you may want to change are in [config.h](firmware/src/config.h).

| Folder | What is in it |
|---|---|
| [programmer](programmer) | PlatformIO project 1: for the Nano |
| [firmware](firmware) | PlatformIO project 2: for the GS3, with [manual](firmware/README.md), tests and notes |
| [firmware/docs](firmware/docs) | How the board and the probes work, and which 1.16 problems are fixed |

## How it was tested
In a simulated chip: 349 runs with broken sensors, random button presses, power
cuts and damaged settings (no safety rule broken), and 83 runs side by side with the original. 67 of
those matched; the other 16 are explained in [the results](firmware/test/results.txt).
Those side-by-side runs were made with v0.1. v0.2 changed the display and made any temperature
probe fault stop both heaters; the display was compared screen by screen with 1.16.

---
This is a hobby project. It is not made, approved or supported by La Marzocco or Gicar.

License: [MIT](LICENSE). Exceptions: `programmer/src/main.cpp` is the ArduinoISP example by Randall Bohn
(BSD license), and the IoT module firmware in `iot-module` is GPL-3.0, because it uses a GPL-3.0
library (its protocol library `iot-module/lib/gs3link` is MIT). The simulator tests in
`firmware/test/sim` are GPL-3.0 too, because they are built with simavr.
