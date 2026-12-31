# make            -> new keypad (power on key 3)
# make old        -> original keypad (power on key 6)
# make as116      -> all differences from 1.16 off, for the comparison test
# make test       -> drain, power cut and FN tests, on this computer
# make sim        -> the virtual board (test/sim), and .bin files of both builds for it
MCU     = atmega32
F_CPU   = 11059200UL
CFLAGS  = -mmcu=$(MCU) -DF_CPU=$(F_CPU) -std=gnu11 -Os -Wall -Wextra \
          -ffunction-sections -fdata-sections -fshort-enums -flto -Isrc
LDFLAGS = -mmcu=$(MCU) -Os -flto -Wl,--gc-sections

# Listed by hand so that every build is the same. Add new files at the end.
SRC = src/io/board.c src/core/brew.c src/io/flow.c src/vitals/heating.c \
      src/io/keypad.c src/display/lcd.c src/display/leds.c src/rs232/link.c \
      src/app/machine.c src/main.c src/app/menu.c src/io/outputs.c \
      src/vitals/pid.c src/io/rtc.c src/display/screen.c src/io/sensors.c \
      src/core/settings.c src/core/statistics.c src/core/tea.c \
      src/io/timing.c src/vitals/water.c src/core/drain.c \
      src/display/texts.c src/io/temperature.c \
      src/app/buttons.c src/core/warmup.c \
      src/core/scale.c src/app/notice.c
HDR = $(wildcard src/*.h src/*/*.h)

all: build/gs3core_power-key3.hex
old: build/gs3core_power-key6.hex

build/gs3core_power-key3.elf: $(SRC) $(HDR) Makefile
	@mkdir -p build
	avr-gcc $(CFLAGS) $(EXTRA) $(LDFLAGS) $(SRC) -lm -o $@
build/gs3core_power-key6.elf: $(SRC) $(HDR) Makefile
	@mkdir -p build
	avr-gcc $(CFLAGS) $(EXTRA) -DOLD_KEYPAD $(LDFLAGS) $(SRC) -lm -o $@
%.hex: %.elf
	avr-objcopy -O ihex -R .eeprom $< $@
	avr-size $<
%.bin: %.elf
	avr-objcopy -O binary -R .eeprom $< $@
sim: build/gs3core_power-key3.bin build/gs3core_power-key6.bin
	sh test/sim/build.sh
# All deliberate differences switched off, for test/compare.py
AS116 = -DBOILER_DRAIN=0 -DSEPARATE_PID_GAINS=0 -DSTANDBY_AFTER_POWER_CUT=0 -DIGNORE_EARLY_FN_TAP=0 -DPT1000_FORMULA=0 -DCHECK_CLOCK_RUNS=0 \
        -DCHECK_ALL_SETTINGS=0 -DPREBREW_STOP_STOPS_PUMP=0 -DIGNORE_ZERO_DOSE=0 -DKEEP_SETTINGS_COPY=0 -DREQUIRE_RS232_ECHO=1 \
        -DCOMBINATION_FIRST=0 -DTEACH_HOLD=50 -DTECH_MENU_HOLD=100 -DREADY_WITHIN=0 -DWARMUP_TIMER_S=0 -DLINK_PROTOCOL=0 -DFN4_SCALE=0
as116: $(SRC) $(HDR)
	@mkdir -p build
	avr-gcc $(CFLAGS) $(AS116) $(LDFLAGS) $(SRC) -lm -o build/as116_new.elf
	avr-gcc $(CFLAGS) $(AS116) -DOLD_KEYPAD $(LDFLAGS) $(SRC) -lm -o build/as116_old.elf
	avr-objcopy -O binary -R .eeprom build/as116_new.elf build/new.bin
	avr-objcopy -O binary -R .eeprom build/as116_old.elf build/old.bin
test:
	@mkdir -p build
	cc -w -fshort-enums -Itest/host -Isrc test/host/control_test.c src/core/*.c src/app/*.c \
	   src/vitals/*.c src/io/keypad.c src/io/outputs.c src/io/timing.c src/io/flow.c src/io/temperature.c src/display/texts.c -lm -o build/control_test
	build/control_test
clean:
	rm -rf build
.PHONY: all old as116 test sim clean
.PRECIOUS: %.elf
