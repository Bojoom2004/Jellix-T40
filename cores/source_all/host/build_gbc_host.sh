#!/bin/bash
# Хост-сборка и прогон тестов ядра GB/GBC (ПК/WSL, обычный gcc). Использование: ./build_gbc_host.sh
set -e
cd "$(dirname "$0")"
CC=${CC:-gcc}
FL="-std=gnu99 -O2 -fno-strict-aliasing -Wall -Wno-unused-function -I../core"
$CC $FL -c ../core/jx_core_gbc.c -o /tmp/jx_core_gbc.o
$CC $FL -c ../third_party/minigb-apu/minigb_apu.c -o /tmp/minigb_apu.o 2>/dev/null || $CC $FL -DMINIGB_APU_AUDIO_FORMAT_S16SYS -c ../third_party/minigb-apu/minigb_apu.c -o /tmp/minigb_apu.o
$CC $FL host_test_gbc.c /tmp/jx_core_gbc.o /tmp/minigb_apu.o -o /tmp/host_test_gbc
echo "build OK -> /tmp/host_test_gbc"
