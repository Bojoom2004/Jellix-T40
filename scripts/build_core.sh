#!/bin/bash
# build_core.sh NAME DATA_ADDR   — ядро на libretro-адаптере по cores/source_all/manifests/NAME.conf (snes, nes_qn, md через mdn, ...).
# DATA_ADDR — адрес секции .data (должен быть ПОСЛЕ конца .text, кратно 0x1000): snes 0x514a0000, md(mdn) 0x514d8000. Если "overlaps" — увеличьте.
# Результат: $OUT/cores_NAME/NAME.so (только если валидатор сказал ПРИНЯТО)
set -e; . "$(dirname "$0")/env.sh"
N=$1; export JX_OUT="$OUT/cores_$N"; rm -rf "$JX_OUT"
DATA_ADDR=${2:?нужен DATA_ADDR} TAILN=8 bash "$JX_SRC/tools/build_lr_local.sh" "$N" "$2"
