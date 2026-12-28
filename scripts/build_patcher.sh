#!/usr/bin/env bash
set -euo pipefail
. "$(dirname "$0")/env.sh"
mkdir -p "$OUT/patcher"
cd "$JX_T40"
ulimit -s unlimited
python3 "$JX_T40/scripts/t40m.py" "$KIT/apps/patcher/patcher.c" --type app --vaddr 0x65400000 --name patcher -I "$EMU_SRC/act" --out "$OUT/patcher" --cflag=-std=gnu99 --cflag=-O0 --cflag=-g0 --cflag=-fno-inline --cflag=-fno-unit-at-a-time -D JX_TARGET_ACT
test -s "$OUT/patcher/patcher.app"
file "$OUT/patcher/patcher.app"

# Rebuild with the repository T40 toolchain.
