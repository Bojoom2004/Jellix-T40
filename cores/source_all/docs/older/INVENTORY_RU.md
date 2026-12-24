# Фаза 0: инвентаризация присланного (10.12.2026)

Источник данных: список файлов и содержимое архивов `исходникmaster.zip.001–006` (24 zip внутри), `Ис40_tool_T40b.zip.001–003`, `source.zip`, `со.zip`.
Счётчики — по именам файлов в архивах. Исходники **не собирались** (sde-gcc в моей песочнице не запускается).

## 1. Таблица «что реально прислано»
| система | папка/архив | форк/версия | язык (.c / .cpp / asm) | чего не хватает |
|---|---|---|---|---|
| NES | `source/nes/jx_core_nes.c` (своё, собирается у владельца) | сборка 1.6 | C | тест-ROM только `cpu.nes`, `ppu.nes`; blargg-наборов нет |
| NES (замена) | `QuickNES_Core-master`, `InfoNES-master`, `fceux-master` | libretro QuickNES / jay-kumogata InfoNES (+порты gba/ds) / FCEUX | **C++** (36 / 157 / 326 .cpp) | нужен C++ в T40 (п.3) |
| MD/Genesis + SMS/GG | `picodrive-master`, `picodrive-irixxxx-FunKey`, `sms_sdl-master` | notaz / irixxxx / (SMS only) | C (228 / 178 / 42 .c) + ARM `.s/.S` | ядра CPU на C есть; ARM-asm исключать; тест-ROM нет |
| SNES | `snes9x2002-master`, `PocketSNES-master`, `pocketsnes-master` (две копии разных форков) | Snes9x 2002 / PocketSNES | snes9x2002 — **чистый C** (62 .c, `.S` — 16 asm-файлов опционально); PocketSNES — C++ | тест-ROM нет |
| GBA | `gpsp-a320`, `regba-master`, `ReGBA-master (1)` (почти дубль) | gpSP 0.9 (a320) / TempGBA 1.45 (ReGBA) | C (15 / 40 .c), MIPS-динарек: `mips_emit.h`+`mips_stub.S` (gpsp), `source/mips/` (regba) | BIOS: в ReGBA есть HLE-замена (`bios/source/*.s`); тест-ROM нет |
| PS1 | `pcsx4all_rs97_rg350-master`, `lightrec-master` | pcsx4all RS-97/RG350 / lightrec | C (50 .c + 5 .cpp), MIPS-рекомпилятор `src/recompiler/mips` | **BIOS PS1 (scph*.bin) — только от владельца**; образов нет |
| CPS1/CPS2 | `fba-sdl-rs97-master` | FBA SDL RS-97 | **C++** (687 .cpp) | C++ в T40; ROM-сеты под эту версию FBA |
| Neo Geo | `gngeo-gngeo`, `neo4all-master` | gngeo / neo4all | gngeo — C (79 .c, Cyclone/DrZ80 — ARM-asm); neo4all — C++ | `neogeo.zip` (BIOS) и ROM-сеты от владельца |
| MAME | `mame4all-master`, `mame4all-rs97-master` | MAME4ALL 0.37b5 (rs97 — форк) | **C++** (1137 / 1138 .cpp) | C++ в T40; ROM-сеты |
| Java | `phoneME-master`, `pspkvm-master` | phoneME / PSPKVM | C, огромные (15 939 / 7 657 файлов) | опционально (фаза 9) |
| GB/GBC | `Walnut-CGB`, `gambatte`, `gnuboy` | — | — | **не трогаем** (по заданию) |

Присланы все системы из ожидаемого набора. Отдельного FBA-ядра для Neo Geo нет — FBA покрывает и CPS, и Neo, но это C++.

## 2. Инструмент и дерево
| что | состояние |
|---|---|
| `T40_tool` (T40b) | `scripts/t40.py` есть; **`t40m.py` в архиве нет** — `tools/patch_t40.py` создаёт его из `t40.py` (см. п.4 «решения») |
| `source.zip` | есть `core/jx_core.h`, `jx.h`, `jx_pace.h`, `jx_gfx.c`, `act/*`, `nes/*`, host-тесты |
| `со.zip` | штатный `psp_rel` (SDK + `bin/*.so`: nes, gbc, md, sfc… — stripped). **Нет** `libg1/libgb1/libm1/libsfc/libsg1/libsg2/libp1.so`, `g1_bios.dat` и логов `launcher_log.txt`/`emulator_log.txt` — их нет среди прикреплённых файлов этого диалога |
| `SYSCALL_TABLE_X350.csv` | в T40b: `inputs/` (там же эталон `ref_g1test_so_clang/libg1.so` и `ref_t35_working_sde_builds`) |

## 3. Находки, влияющие на весь план
1. **C++ в T40 не собирается.** `t40.py` берёт только `.c/.S/.s`; в SDE есть `cc1plus` и `libstdc++.a`, но с `-fno-builtin`, без libc и malloc рабочий C++ — отдельная задача. Это блокирует: QuickNES, FCEUX, PocketSNES, FBA (CPS), MAME4ALL, neo4all. [СТАТИКА]
2. **Чистый C-путь** есть для: NES (своё ядро), MD (picodrive), SNES (snes9x2002), GBA (gpsp/regba), Neo Geo (gngeo), PS1 (pcsx4all, 5 .cpp надо проверить). CPS1/CPS2 и MAME без C++ не сделать.
3. **`data-addr`**: в штатных `.so` данные лежат сразу за `.text` (ALIGN 0x1000): `md.so` text 0x9da34 → data 0x4349e000, `gbc.so` 0x43413000 [СТАТИКА, ELF из со.zip]. Фиксированный `0x51410000` годится только при `.text` ≤ 64 КиБ — а штатный `libgb1` по §10.2 занимает ~83 КиБ. Для md/sfc/gba (сотни КиБ) `0x51410000` невозможен. Поэтому **по умолчанию `--data-addr auto`**, а требование «данные строго по 0x51410000» из §13 валидатор выполняет только при `--data 0x51410000`. Единственный эталонный `.so` в T40b (`inputs/ref_g1test_so_clang/libg1.so`, text 3,4 КиБ) имеет данные по `0x51402000`, т.е. `0x51410000` им тоже не подтверждается — он подтверждён только вашим рабочим NES. Нужно ваше решение (вопрос 1).

## 4. Что сделано в фазе 0
| артефакт | что делает |
|---|---|
| `tools/patch_t40.py` → `t40m.py` | `--cflag`, несколько входов, `--so-profile legacy/tune/fast`, `--data-addr auto`, `--dry-run`; `tune=24kec` для `.so` (исправлен баг §7.1); необязательные флаги пробуются на пустом файле и пропускаются, если sde-gcc их не знает |
| `buildso.sh`, `build.sh`, `tools/build_core.sh` | без зашитых путей (`JX_SRC`, `JX_T40`, `JX_OUT`, `JX_PROFILE`, `JX_DATA`, `JX_EXTRA`); после сборки сразу валидатор |
| `manifests/*.conf` + `tools/build_manifest.sh` | манифест на каждое ядро (исходники, бюджеты, статус). `build_manifest.sh nes`, `--list`, `--all`. Сейчас `ready` только `nes` |
| `tools/validate_so.py` (+ `tests/test_validate_so.py`) | §13: FPU (17/49/57/53/61 и COP1X), MIPS64, DSP, импорты, `.dlsym/.dlstr` + `jx_core_get_api`, база/данные, бюджеты `.text/.bss`, метрики. Анализ по размерам функций из `.symtab`, чтобы таблицы внутри `.text` не давали ложных срабатываний |
| `tools/ab_flags.sh` | три профиля на одно ядро, сравнение размера и метрик кода (скорость — только на консоли) |
| `tools/check_target.sh` | предварительная проверка исходников против настоящих заголовков SDE+ActSDK обычным gcc |

**`mem_needed` валидатор не проверяет** — число лежит в данных ядра. Бюджет сверяется при прогоне хост-теста (`info()->mem_needed`).

## 5. Проверено / не проверено
Проверено на ПК (aarch64, gcc 11): валидатор на 9 синтетических ELF; `check_target.sh` для `nes/jx_core_nes.c` — OK (нет FP, нет лишних символов); `build_manifest.sh` читает манифесты; `patch_t40.py` применяется к вашему `t40.py`, `--dry-run` печатает ожидаемые команды.
**Не проверено:** любая сборка sde-gcc, любой запуск на консоли, `-march=24kec` и `-mno-check-zero-division` в 3.4.4, обработка `t40m.py` в реальном WSL.
