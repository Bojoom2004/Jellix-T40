#!/usr/bin/env bash
set -euo pipefail
. "$(dirname "$0")/env.sh"

test -s "$OUT/manager/manager_patched_blob.c"
mkdir -p "$OUT/patcher"
cd "$JX_T40"
ulimit -s unlimited

RUNTIME_LIB="$JX_T40/tools/runtime/lib"
if [ -d "$RUNTIME_LIB" ] && [ -e /lib/i386-linux-gnu/ld-linux.so.2 ] && [ -e /lib/i386-linux-gnu/libc.so.6 ]; then
  cp -L /lib/i386-linux-gnu/ld-linux.so.2 "$RUNTIME_LIB/ld-linux.so.2"
  cp -L /lib/i386-linux-gnu/libc.so.6 "$RUNTIME_LIB/libc.so.6"
fi

python3 "$JX_T40/scripts/t40m.py" \
  "$KIT/apps/patcher/patcher.c" \
  "$KIT/apps/patcher/patcher_fs.c" \
  "$OUT/manager/manager_patched_blob.c" \
  --type app --vaddr 0x65400000 --name patcher \
  -I "$EMU_SRC/act" -I "$KIT/apps/patcher" \
  --out "$OUT/patcher" \
  --cflag=-std=gnu99 --cflag=-O0 --cflag=-g0 \
  --cflag=-fno-inline --cflag=-fno-unit-at-a-time \
  -D JX_TARGET_ACT

test -s "$OUT/patcher/patcher.app"
file "$OUT/patcher/patcher.app"
