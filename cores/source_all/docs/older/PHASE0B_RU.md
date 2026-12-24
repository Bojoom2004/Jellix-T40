# Фаза 0 (дополнение) — ответы по пунктам 1–5

## 1. NES и data-addr
`manifests/nes.conf` содержит `DATA_ADDR=0x51410000`; `tools/build_manifest.sh nes` передаёт его как `--data-addr 0x51410000`. Валидатор вызывается с `--data 0x51410000`
(строгая проверка). Остальные ядра — `auto`. Профиль флагов для A/B по NES: `tools/ab_flags.sh nes <исходники>` (раскладка не меняется).
Принято ваше основание (.data сразу за .text, выровнено на 4 КиБ +0x20). Это у штатных ядер X350 я проверить не могу: их файлов (libm1/libg1/libp1/libgb1) в присланном нет.

## 2. md.so и «0x4349e000»
Файл — `psp_rel/bin/md.so` из `со.zip` (741 868 байт, дата файла 26.03.2023, stripped, экспорты `Emu_Init`/`Emu_Exit`, база `0x43400000`, `e_flags=0x70001001`).
Это не штатное ядро X350 (у тех экспорт `<SYS>_SO_VERSION` + `get_plugin_info`, по вашим словам), а библиотека из дерева ActSDK. Адрес `0x4349e000` — вывод моего разбора ELF;
вы правы, что для X350 он ничего не доказывает, и я снимаю его как довод: **цифра не подтверждена для X350**.
Таблица секций (мой Python-аналог `sde-readelf -S`, sde-readelf у меня не запускается):
```
[ 1] .init   PROGBITS 43400000 000074 000020 AX
[ 2] .text   PROGBITS 43400020 000094 09d9cc AX
[ 3] .fini   PROGBITS 4349d9ec 09da60 000020 AX
[ 4] .dlsym  PROGBITS 4349da0c 09da80 000010 A
[ 5] .dlstr  PROGBITS 4349da1c 09da90 000018 A
[ 6] .ctors  PROGBITS 4349e000 09daa8 00000c AW
[ 7] .dtors  PROGBITS 4349e00c 09dab4 00000c AW
[ 8] .data   PROGBITS 4349e018 09dac0 0174cc AW
[ 9] .sbss   NOBITS   434b54e4 0b4f8c 000106 AW
[10] .bss    NOBITS   434b55ec 0b4f8c 0a775c AW
PT_LOAD: off 0x74 va 0x43400000 filesz 0x9da34 RX | off 0x9daa8 va 0x4349e000 filesz 0x174e4 memsz 0xbed48 RW
```
Для сверки на вашей стороне: `sde-readelf -S -l md.so`. Сами `.ctors/.dtors` есть в штатном `so.xn` — полезно для C++ (п.3).
`inputs/ref_g1test_so_clang/libg1.so` принимаю как тестовую, не эталон.

## 3. C++ без патча T40 (пилот QuickNES)
* `tools/sdegxx.py` — `.cpp` → `.o` отдельным `sde-g++` (использует окружение `t40m.setup_runtime`, T40 не меняется). `tools/build_core_cpp.sh` потом отдаёт `.o` в `t40m.py` через `--link-lib`.
* Флаги C++: `-fno-exceptions -fno-rtti -fno-use-cxa-atexit` (+ `-fno-threadsafe-statics`: в 3.4.4, возможно, неизвестен — пробуется и пропускается), без `-std` (3.4 не знает `-std=gnu++98`), без libstdc++/iostream.
* `quicknes/jx_cxx_rt.cpp` — `operator new/delete`, `malloc/calloc/realloc/free`, `strlen/strchr/toupper`, `__cxa_pure_virtual` поверх арены хоста; `core/jx_ll.c` — `__divdi3/__udivdi3/__moddi3/__umoddi3` (в QuickNES есть деление `long long`; libgcc не линкуется). Деление проверено на 2 млн случайных пар против нативного.
* `quicknes/jx_export.c` — `_init/_fini` + `DL_EXPORT_SYMBOL` как C-файл (заголовки SDK не совместимы с C++).
* `t40m.py --so-cxx` дописывает в линкер-скрипт `.gnu.linkonce.*` (g++ кладёт vtable/inline-функции туда; в штатном `so.xn` их нет).
* QuickNES: взят `nes_emu/` без `tools/` и без `nes_ntsc.cpp` (единственный файл с float). Остальной код float-free. Патчи: статические `Nes_State` → ленивый `new`
  (глобальные конструкторы на прошивке — [ГИПОТЕЗА], что не запустятся); `fprintf(stderr)` убран. Лицензия LGPL-2.1.
* **Проверено на ПК** (g++ 11, те же `-fno-*`, арена как у хоста): `quicknes/build_host.sh` + `/tmp/qn_host/host_test_qn nes/test/cpu.nes 300`: загрузка, 300 кадров, звук 366,7 пар/кадр (22050 Гц), save/load, reload/unload — OK.
  Пик арены 288 КБ на мини-ROM 16 КБ. Единственное замечание: у `ppu.nes` после перезагрузки состояния отличается 1 байт blob при одинаковом кадре — не разобрано.
* **Не проверено:** сборка sde-g++ 3.4.4 (C++98, GCC 3.4 строже/старее: возможны ошибки шаблонов, `__attribute`, бит-полей); ctors; скорость; реальные игры (кроме двух самодельных ROM).
* **Вопрос по памяти:** QuickNES копирует PRG/CHR из ROM в арену: `mem_needed` взят 3 МБ против ориентира ≤512 КБ из §5 (текущее ядро — 146 КБ). Допустимо?

## 4. Аркады → мост к штатным ядрам
CPS/MAME из плана убраны. Для моста нужны сами штатные `.so` X350: **пришлите `libm1.so`, `libsfc.so`, `libg1.so` (и остальные `lib*+.so`)** — присланные архивы их не содержат.
`tools/dump_plugin_info.py lib.so --symbol get_plugin_info` выводит все экспорты `.dlsym`, `<SYS>_SO_VERSION`, дизассемблирует функцию, находит возвращаемый указатель и дампит структуру
(слова/строки/указатели на код). Проверено только на `md.so`/`nes.so` из со.zip (там экспорты `Emu_Init/Emu_Exit`): декодер и разбор `.dlsym` работают. Настоящую структуру `get_plugin_info` я не видел.

## 5. Статус
Ничего из перечисленного не собрано sde-gcc/sde-g++ и не запущено на консоли. Фаза 1 не стартовала. Что подготовлено: скрипты, NES-манифест с явным `0x51410000`, пилот QuickNES (`manifests/nes_qn.conf`, STATUS=unbuilt).
Порядок портов принят: NES → MD (picodrive) → SNES → GBA → Neo Geo → PS1.

## Что запустить в WSL (по порядку)
```bash
wsl -d T40-ActSDK
export JX_SRC=/mnt/d/Jellix/source  JX_T40=/mnt/d/T40/T40_tool
python3 $JX_SRC/tools/patch_t40.py $JX_T40                  # создаёт scripts/t40m.py
$JX_T40/tools/runtime/lib/ld-linux.so.2 --library-path $JX_T40/tools/runtime/lib $JX_T40/toolchain/06.61/bin/sde-gcc --version   # запуск sde-gcc: пришлите вывод
$JX_SRC/tools/build_manifest.sh nes                         # nes.so с --data-addr 0x51410000 + валидатор; пришлите build.log и validate.txt
# затем пилот C++ (отдельно, не вместо nes.so):
$JX_SRC/tools/build_manifest.sh nes_qn                      # пришлите out/nes_qn/cxx/cxx_build.log
```
