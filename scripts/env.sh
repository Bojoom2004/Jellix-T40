# source scripts/env.sh  — пути комплекта (работает из любой папки)
export KIT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export JX_T40="$KIT/toolchain/T40_new"          # T40: t40m.py + sde-gcc 3.4.4 + ActSDK (заголовки/stub-библиотеки)
export JX_SRC="$KIT/cores/source_all"           # исходники ядер, manifests/, tools/
export EMU_SRC="$KIT/emulator"                  # исходники emulator.app (act/ core/ ui/)
export OUT="${OUT:-$KIT/out}"; mkdir -p "$OUT"
