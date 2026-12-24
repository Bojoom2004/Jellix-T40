#!/bin/bash
# build.sh NAME VADDR OUTDIR SRC... [-- extra t40m args]  — собрать .app (лаунчер/эмулятор). Пути больше не зашиты.
#   JX_SRC (по умолчанию каталог скрипта), JX_T40 (по умолчанию ~/T40_tool)
set -e
N=$1; V=$2; O=$3; shift 3
JX_SRC=${JX_SRC:-$(cd "$(dirname "$0")" && pwd)}
JX_T40=${JX_T40:-$HOME/T40_tool}
[ -f "$JX_T40/scripts/t40m.py" ] || python3 "$JX_SRC/tools/patch_t40.py" "$JX_T40"
cd "$JX_T40"
python3 scripts/t40m.py "$@" --type app --vaddr $V --name $N -I $JX_SRC/act -I $JX_SRC/core -I $JX_SRC/ui --out $O --cflag=-std=gnu99 --cflag=-include --cflag=types.h -D JX_TARGET_ACT
