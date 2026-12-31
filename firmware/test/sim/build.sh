#!/bin/sh
# build.sh - builds the virtual board (bench), the fault tests (stress) and
# the PID comparison (pidtest).
# Fetches simavr (GPL-3.0) at a fixed version into ./simavr, builds only its
# core and the ATmega32, without libelf: the bench loads plain .bin files.
# Needs git, a C compiler and the avr-libc headers (from avr-gcc or PlatformIO).
# Optional: AVR_INCLUDE=/path/to/avr/include  SIMAVR_COMMIT=<commit>
set -e
cd "$(dirname "$0")"
COMMIT=${SIMAVR_COMMIT:-56ceb63de7a9529f24eddd3f5114c6a38fb3a1ae}

if [ -z "$AVR_INCLUDE" ]; then
  if command -v avr-gcc >/dev/null 2>&1; then
    AVR_INCLUDE="$(dirname "$(command -v avr-gcc)")/../avr/include"
  else
    AVR_INCLUDE="$HOME/.platformio/packages/toolchain-atmelavr/avr/include"
  fi
fi
[ -f "$AVR_INCLUDE/avr/io.h" ] || { echo "avr-libc headers not found; set AVR_INCLUDE"; exit 1; }

if [ ! -d simavr/.git ]; then
  git clone --quiet https://github.com/buserror/simavr.git simavr
fi
git -C simavr checkout --quiet "$COMMIT"

S=simavr/simavr
B=obj
mkdir -p $B inc
ln -sfn ../$S/sim inc/simavr
# simavr's own Makefile writes these two; only the ATmega32 is needed here
cat > $B/sim_core_config.h <<'EOF'
#ifndef __SIM_CORE_CONFIG_H__
#define __SIM_CORE_CONFIG_H__
#define CONFIG_SIMAVR_VERSION "bench"
#define CONFIG_MEGA32 1
#endif
EOF
cat > $B/sim_core_decl.h <<'EOF'
#ifndef __SIM_CORE_DECL_H__
#define __SIM_CORE_DECL_H__
#include "sim_core_config.h"
extern avr_kind_t mega32;
extern avr_kind_t * avr_kind[];
#ifdef AVR_KIND_DECL
avr_kind_t * avr_kind[] = { &mega32, NULL };
#endif
#endif
EOF
# no libelf: firmware comes in as a .bin file
cat > $B/no_elf.c <<'EOF'
int elf_read_firmware(const char *f, void *fw) { (void)f; (void)fw; return -1; }
const char *sim_default_mcu = 0;
EOF

CC=${CC:-cc}
INC="-I$B -I$S/sim"
for f in $S/sim/*.c; do
  case $f in *sim_elf.c|*sim_dwarf.c|*run_avr.c) continue;; esac
  $CC -O2 -w -c $INC "$f" -o $B/$(basename "$f" .c).o
done
for f in sim_mega32 sim_megax; do
  $CC -O2 -w -c $INC -I"$AVR_INCLUDE" -D__AVR_ATmega32__ $S/cores/$f.c -o $B/$f.o
done
$CC -O2 -w -c $B/no_elf.c -o $B/no_elf.o

LIB=../../../iot-module/lib/gs3link/src
$CC -O2 -w -Iinc $INC -I$LIB bench.c  $LIB/gs3link.c $B/*.o -lm -o bench
$CC -O2 -w -Iinc $INC -I$LIB stress.c $LIB/gs3link.c $B/*.o -lm -o stress
# 1.16 has one set of PID gains: compare with the shared-gains version
$CC -O2 -w -fshort-enums -DSEPARATE_PID_GAINS=0 -I../../src -I../host -Iinc $INC \
    pidtest.c ../../src/vitals/pid.c $B/*.o -lm -o pidtest
echo "built: bench, stress, pidtest"
