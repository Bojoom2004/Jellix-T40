#!/usr/bin/env bash
# Prepare split T40 and light-kit archives for local development.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
command -v unzip >/dev/null || { echo 'unzip is required' >&2; exit 2; }
command -v python3 >/dev/null || { echo 'python3 is required' >&2; exit 2; }
TMP="$(mktemp -d /tmp/jellix-t40-setup-XXXXXX)"
trap 'rm -rf "$TMP"' EXIT

if [[ ! -f toolchain/T40_new/scripts/t40m.py ]]; then
  if [[ -f toolchain_T40.zip ]]; then
    T40_ZIP="toolchain_T40.zip"
  elif [[ -f toolchain_T40.zip.part00 && -f toolchain_T40.zip.part01 && -f toolchain_T40.zip.part02 ]]; then
    T40_ZIP="$TMP/toolchain_T40.zip"
    cat toolchain_T40.zip.part00 toolchain_T40.zip.part01 toolchain_T40.zip.part02 > "$T40_ZIP"
  else
    echo 'Missing toolchain_T40.zip or all three .part files' >&2; exit 2
  fi
  unzip -tq "$T40_ZIP"
  unzip -oq "$T40_ZIP" -d "$ROOT"
fi
test -f toolchain/T40_new/scripts/t40m.py

if [[ ! -f cores/source_all/tools/build_lr_local.sh ]]; then
  [[ -s jellix_build_kit_light.zip ]] || { echo 'Missing jellix_build_kit_light.zip' >&2; exit 2; }
  mkdir -p "$TMP/light"
  unzip -oq jellix_build_kit_light.zip -d "$TMP/light"
  SRC="$(find "$TMP/light" -type f -path '*/cores/source_all/tools/build_lr_local.sh' -print -quit)"
  [[ -n "$SRC" ]] || { echo 'Core build tools not found inside light archive' >&2; exit 3; }
  KIT="$(dirname "$(dirname "$(dirname "$(dirname "$SRC")")")")"
  mkdir -p cores/source_all
  cp -an "$KIT/cores/source_all/." "$ROOT/cores/source_all/"
fi
test -f cores/source_all/tools/build_lr_local.sh
test -f cores/source_all/tools/validate_so.py
echo 'T40 kit prepared. Read docs/DEVELOPMENT_RU.md.'
