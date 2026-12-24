#!/bin/bash
# build_gba.sh [DATA_ADDR]  — GBA (gpSP, динарекомпилятор MIPS). Результат $OUT/gba/gba.so
set -e; . "$(dirname "$0")/env.sh"
export JX_OUT="$OUT/gba"; rm -rf "$JX_OUT"
DATA_ADDR=${1:-0x514c6000} bash "$JX_SRC/tools/build_gba.sh"
