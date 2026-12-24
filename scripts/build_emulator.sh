#!/bin/bash
# build_emulator.sh [OUTDIR]  — собирает emulator.app (vaddr 0x68800000) из emulator/act/*.c; результат OUTDIR/emulator.app
set -euo pipefail; . "$(dirname "$0")/env.sh"
O="${1:-$OUT/emulator}"; rm -rf "$O"; mkdir -p "$O"
cd "$JX_T40"
python3 scripts/t40m.py "$EMU_SRC/act/jlxe_main.c" "$EMU_SRC/act/act_hal.c" "$EMU_SRC/act/act_audio.c" --with-sound \
  --type app --vaddr 0x68800000 --name emulator -I "$EMU_SRC/act" -I "$EMU_SRC/core" -I "$EMU_SRC/ui" --out "$O" \
  --cflag=-std=gnu99 --cflag=-O0 --cflag=-g0 --cflag=-fno-inline --cflag=-fno-unit-at-a-time --cflag=-include --cflag=types.h -D JX_TARGET_ACT 2>&1 | tee "$O/t40m-console.log" | grep -iE "error|undefined|ГОТОВО|ОШИБКА|warning: implicit"
ls -la "$O/emulator.app"
