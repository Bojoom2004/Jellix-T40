#!/usr/bin/env bash
# Prepare split T40 and light-kit archives for local development.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
command -v unzip >/dev/null || { echo 'unzip is required' >&2; exit 2; }
command -v python3 >/dev/null || { echo 'python3 is required' >&2; exit 2; }

if [[ ! -f toolchain/T40_new/scripts/t40m.py ]]; then
  if [[ -f toolchain_T40.zip ]]; then
    ZIP=toolchain_T40.zip
  elif [[ -f toolchain_T40.zip.part00 && -f toolchain_T40.zip.part01 && -f toolchain_T40.zip.part02 ]]; then
    ZIP="$(mktemp /tmp/t40-XXXXXX.zip)"
    cat toolchain_T40.zip.part00 toolchain_T40.zip.part01 toolchain_T40.zip.part02 > "$ZIP"
    trap 'rm -f "$ZIP"' EXIT
  else
    echo 'Missing toolchain_T40.zip or all three .part files' >&2; exit 2
  fi
  unzip -tq "$ZIP"
  unzip -oq "$ZIP" -d "$ROOT"
fi
test -f toolchain/T40_new/scripts/t40m.py

if [[ ! -f cores/source_all/tools/build_lr_local.sh ]]; then
  [[ -s jellix_build_kit_light.zip ]] || { echo 'Missing jellix_build_kit_light.zip' >&2; exit 2; }
  TMP="$(mktemp -d)"
  trap 'rm -rf "$TMP"; [[ -z "${ZIP:-}" ]] || rm -f "$ZIP"' EXIT
  unzip -oq jellix_build_kit_light.zip -d "$TMP"
  SRC="$(find "$TMP" -type f -path '*/cores/source_all/tools/build_lr_local.sh' -print -quit)"
  [[ -n "$SRC" ]] || { echo 'Core build tools not found inside light archive' >&2; exit 3; }
  KIT="$(dirname "$(dirname "$(dirname "$(dirname "$SRC")")")")"
  cp -an "$KIT/cores/source_all/." "$ROOT/cores/source_all/"
fi
test -f cores/source_all/tools/build_lr_local.sh
test -f cores/source_all/tools/validate_so.py
echo 'T40 kit prepared. Read docs/DEVELOPMENT_RU.md.'