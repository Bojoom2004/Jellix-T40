#!/bin/bash
# test_core.sh CORE.so ROM [FRAMES] [out.ppm] — прогон ядра на ПК интерпретатором MIPS (tools/mipsrun): хэш кадров и инструкций на кадр.
# Хэш должен совпадать до/после оптимизации (это проверка «картинка не изменилась»). NOKEYS=1 — без случайных кнопок.
. "$(dirname "$0")/env.sh"; NOKEYS=1 "$KIT/tools/mipsrun" "$1" "$2" "${3:-300}" "${4:--}" 2>&1 | grep -iE "hash|на кадр|core log|ошиб"
