# Jellix build kit — комплект для сборки своих .so (ядра эмуляторов) и .app (emulator.app) для X350 / J6 (ATS3603)

Начните с `docs/HANDBOOK_RU.md` (главный документ), затем `docs/LESSONS_RU.md` (что мерили и что сработало).

Содержимое
- `toolchain/T40_new/` — готовый кросс-тулчейн (sde-gcc 3.4.4, MIPS32r2 soft-float), ActSDK (заголовки и stub-библиотеки), `scripts/t40m.py` (универсальный сборщик .app/.so), x86-32 загрузчик в `tools/runtime`. Запускать на x86-64 Linux (или WSL: `setup_wsl.bat`).
- `emulator/` — исходники emulator.app v1.40 (`act/jlxe_main.c`, `act_hal.c`, `act_audio.c`, заголовки core/ ui/).
- `cores/source_all/` — исходники всех ядер (NES quicknes/fceumm, SNES snes9x2002, MD picodrive, GB, GBA gpSP+dynarec), `manifests/*.conf`, `tools/` (сборка + валидатор).
- `tools/` — `mipsrun` (интерпретатор MIPS на ПК: запускает собранное ядро, считает хэш кадров и инструкции на кадр), `stockrun` (то же для штатных плагинов), исходники.
- `scripts/` — `env.sh`, `build_emulator.sh`, `build_core.sh`, `build_gba.sh`, `test_core.sh` (проверены из этого комплекта: хэш SNES `ab8bcd9a19ad5e73` на smas.sfc/300 кадров воспроизводится).
- `prebuilt/` — рабочие бинарники (emulator v1.40, snes, md, gba_dyn_small, gba_interp, nes_qn, gb).
- `logs_examples/` — настоящие логи с приставки (для обучения чтению perf-строк).

Быстрый старт
```
cd scripts
./build_emulator.sh                     # -> ../out/emulator/emulator.app
./build_core.sh snes 0x514a0000         # -> ../out/cores_snes/snes.so (если валидатор: ПРИНЯТО)
./test_core.sh ../out/cores_snes/snes.so /путь/smas.sfc 300   # хэш + инструкций на кадр
```
Важно: ничего не прошивается этим комплектом. Прошивка флэша — только Actions Video Product Tool (ADFU) руками владельца.

Сборка пакета из частей
Пакет отправлен двумя частями: `jellix_build_kit_light.zip` (всё кроме тулчейна) и `toolchain_T40.zip.part00..NN` (тулчейн).
1) Распаковать light — получится папка `jellix_build_kit/`.
2) Склеить части: Linux `cat toolchain_T40.zip.part* > toolchain_T40.zip`, Windows `copy /b toolchain_T40.zip.part00+toolchain_T40.zip.part01+... toolchain_T40.zip`.
3) Распаковать `toolchain_T40.zip` в `jellix_build_kit/` так, чтобы получилось `jellix_build_kit/toolchain/T40_new/`.

## Сборка непосредственно на GitHub

В репозитории настроен workflow **T40 toolchain + Jellix build** (`.github/workflows/t40.yml`). Он:
1. объединяет `toolchain_T40.zip.part00/01/02` в единый ZIP;
2. проверяет ZIP и распаковывает его в корень рабочей копии (ожидается `toolchain/T40_new/`);
3. устанавливает 32-битные runtime-библиотеки для старых x86-инструментов T40;
4. запускает self-test, если он входит в комплект;
5. собирает `emulator.app` и NES QuickNES `.so`;
6. публикует сборки и диагностические логи как Actions artifact.

Запуск: GitHub → **Actions** → **T40 toolchain + Jellix build** → **Run workflow**. Результаты открываются в завершённом запуске в разделе **Artifacts**. Сборка выполняется на GitHub-hosted Ubuntu runner, не на локальном компьютере.
