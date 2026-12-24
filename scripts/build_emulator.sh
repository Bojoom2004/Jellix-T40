#!/bin/bash
# build_emulator.sh [OUTDIR]  — собирает emulator.app (vaddr 0x68800000) из emulator/act/*.c; результат OUTDIR/emulator.app
set -euo pipefail; . "$(dirname "$0")/env.sh"
O="${1:-$OUT/emulator}"; rm -rf "$O"; mkdir -p "$O"
cd "$JX_T40"
# The legacy 32-bit GCC 3.4.4 cc1 uses deep stack frames on large C translation units.
# Give the compiler an unlimited process stack to avoid its internal stack-canary abort.
ulimit -s unlimited
# Use a matched host i386 glibc pair. Mixing the host loader with the bundled
# legacy libc causes GLIBC_PRIVATE symbol failures in sde-as and other tools.
RUNTIME_LIB="$JX_T40/tools/runtime/lib"
if [ -d "$RUNTIME_LIB" ] && [ -e /lib/i386-linux-gnu/ld-linux.so.2 ] && [ -e /lib/i386-linux-gnu/libc.so.6 ]; then
  cp -L /lib/i386-linux-gnu/ld-linux.so.2 "$RUNTIME_LIB/ld-linux.so.2"
  cp -L /lib/i386-linux-gnu/libc.so.6 "$RUNTIME_LIB/libc.so.6"
fi
python3 scripts/t40m.py "$EMU_SRC/act/jlxe_main.c" "$EMU_SRC/act/act_hal.c" "$EMU_SRC/act/act_audio.c" --with-sound \
  --type app --vaddr 0x68800000 --name emulator -I "$EMU_SRC/act" -I "$EMU_SRC/core" -I "$EMU_SRC/ui" --out "$O" \
  --cflag=-std=gnu99 --cflag=-O0 --cflag=-g0 --cflag=-fno-inline --cflag=-fno-unit-at-a-time -D JX_TARGET_ACT 2>&1 | tee "$O/t40m-console.log" | grep -iE "error|undefined|ГОТОВО|ОШИБКА|warning: implicit"
ls -la "$O/emulator.app"
