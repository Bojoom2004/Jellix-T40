#!/bin/bash
# Хост-тесты ядер на ПК (нативный gcc/g++, Linux/WSL). Запуск: host/run_host_tests.sh [snes|md|nes_qn|libc|all]
# Ядра компилируются под ПК теми же исходниками (без sde-gcc), прогоняются на синтетических ROM (host/roms) через jx_core_api.
# Это проверка ЛОГИКИ (кадр/звук/состояние/настройки/SRAM), а не скорости и не поведения на консоли.
set -e
cd "$(dirname "$0")/.."; R=$PWD; O=${HOST_OUT:-/tmp/jx_host}; mkdir -p $O
want=${1:-all}
build_c_core() {   # build_c_core NAME [extra gcc args]
  local N=$1; shift; . manifests/$N.conf
  local I="" D=(); for d in $INCS; do I="$I -I$d"; done
  for d in "${DEFS[@]}"; do [ "$d" = -DUTYPES_DEFINED ] || D+=("$d"); done
  local SR=""; for s in $SRCS; do case $s in core/jx_libc.c|core/jx_export_lr.c) ;; *) SR="$SR $s";; esac; done
  gcc -O1 -w -std=gnu99 -fsigned-char -fno-strict-aliasing -Icore $I "${D[@]}" -idirafter core/shim $SR host/host_stubs.c host/host_zlib_stubs.c host/host_core.c "$@" -lm -o $O/${N}_host
}
[ -f host/roms/snes_red.sfc ] || python3 host/mkrom_snes.py host/roms/snes_red.sfc
[ -f host/roms/md_red.md ] || python3 host/mkrom_md.py host/roms/md_red.md
if [ $want = all ] || [ $want = libc ]; then echo "== libc"; host/run_libc_test.sh; fi
if [ $want = all ] || [ $want = snes ]; then echo "== snes"; build_c_core snes; $O/snes_host host/roms/snes_red.sfc 300; fi
if [ $want = all ] || [ $want = md ]; then echo "== md"; build_c_core md; $O/md_host host/roms/md_red.md 300; fi
if [ $want = all ] || [ $want = nes_qn ]; then echo "== nes_qn"
  ( cd quicknes; Q=$O/qn; mkdir -p $Q
    FL="-std=gnu++98 -O1 -w -fno-exceptions -fno-rtti -fno-use-cxa-atexit -fno-strict-aliasing -DNO_UNALIGNED_ACCESS -DNDEBUG -include jx_cxx_force.h -I../third_party/quicknes/nes_emu -I. -I../core"
    for f in ../third_party/quicknes/nes_emu/*.cpp jx_cxx_rt.cpp jx_core_quicknes.cpp; do g++ $FL -c $f -o $Q/$(basename $f .cpp).o; done
    gcc -std=gnu99 -O1 -w -c ../core/jx_memfn.c -o $Q/jx_memfn.o; gcc -w -O1 -I../core -c ../host/host_core.c -o $Q/hc.o; g++ $Q/*.o -o $O/nes_qn_host )
  $O/nes_qn_host nes/test/ppu.nes 300 frameskip=1 equalizer=tv sprite_limit=unlimited
fi
