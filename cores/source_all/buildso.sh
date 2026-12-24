#!/bin/bash
# buildso.sh NAME OUTDIR SRC...   — совместимая обёртка над tools/build_core.sh (старая сигнатура).
# Результат: OUTDIR/NAME.so (+ validate.txt). Параметры окружения — в шапке tools/build_core.sh.
set -e
N=$1; O=$2; shift 2
JX_SRC=${JX_SRC:-$(cd "$(dirname "$0")" && pwd)}
JX_OUT=$O exec "$JX_SRC/tools/build_core.sh" "$N" "$@"
