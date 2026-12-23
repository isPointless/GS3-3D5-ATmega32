# Stops every PlatformIO target that would write to the chip.
import sys
from SCons.Script import COMMAND_LINE_TARGETS

BLOCKED = {"upload", "uploadeep", "program", "fuses", "bootloader"}
hit = BLOCKED & {str(t) for t in COMMAND_LINE_TARGETS}
if hit:
    sys.exit("BLOCKED: '%s' would write to the chip. Use avrdude, see README.md in the main folder."
             % ", ".join(sorted(hit)))
