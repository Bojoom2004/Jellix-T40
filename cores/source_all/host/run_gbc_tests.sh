#!/bin/bash
# Прогон хост-тестов ядра GB/GBC (ПК, не консоль). Ждём: все строки PASS.
set -e
cd "$(dirname "$0")"
./build_gbc_host.sh >/dev/null
T=/tmp/host_test_gbc; R=roms; fail=0
chk() { if [ "$2" = "1" ]; then echo "PASS  $1"; else echo "FAIL  $1"; fail=1; fi; }
o=$($T $R/cpu_instrs.gb 3000 --serial 2>/dev/null);  chk "blargg cpu_instrs: Passed all tests" $(echo "$o" | grep -q "Passed all tests" && echo 1 || echo 0)
o=$($T $R/instr_timing.gb 800 --serial 2>/dev/null); chk "blargg instr_timing: Passed" $(echo "$o" | grep -q "Passed" && echo 1 || echo 0)
o=$($T $R/dmg-acid2.gb 120 2>/dev/null);             chk "dmg-acid2: кадр CRC ce11afaf (проверено глазами 10.12.2026)" $(echo "$o" | grep -q "crc=ce11afaf" && echo 1 || echo 0)
o=$($T $R/cgb_red.gbc 10 2>/dev/null);               chk "CGB: палитра BG0 = красный -> RGB565 0xF800" $(echo "$o" | grep -q "px0=f800" && echo 1 || echo 0)
for r in cpu_instrs.gb dmg-acid2.gb cgb_red.gbc; do
  o=$($T $R/$r 600 --state 2>/dev/null); chk "state save/load $r: бит-в-бит после +120 кадров" $(echo "$o" | grep -q "full state IDENTICAL -> OK" && echo 1 || echo 0)
  chk "state $r: битое состояние отклонено" $(echo "$o" | grep -q "corrupted state load rc=-1" && echo 1 || echo 0)
done
gcc -std=gnu99 -O2 -fno-strict-aliasing -DJX_GBC_SINGLE_FETCH -I../core host_test_gbc.c ../core/jx_core_gbc.c ../third_party/minigb-apu/minigb_apu.c -o /tmp/ht_single 2>/dev/null
o=$(/tmp/ht_single $R/cpu_instrs.gb 3000 --serial 2>/dev/null); chk "одиночный диспетчер (gb_run_frame): cpu_instrs Passed" $(echo "$o" | grep -q "Passed all tests" && echo 1 || echo 0)
exit $fail
