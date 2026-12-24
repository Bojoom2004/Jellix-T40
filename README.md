# Jellix-T40 — инструментарий разработки ATS3603

Полный комплект для сборки собственных .app и .so под Actions ATS3603 (MIPS32r2 LE, o32, soft-float), проверки ядер на ПК и запуска CI.

## Быстрый старт
Требуется Linux x86-64 или WSL2 Ubuntu 22.04.

```bash
sudo dpkg --add-architecture i386
sudo apt-get update
sudo apt-get install -y build-essential gcc g++ make python3 unzip zip file libc6-i386 libstdc++6:i386 zlib1g:i386
git clone https://github.com/Bojoom2004/Jellix-T40.git
cd Jellix-T40
bash scripts/setup.sh
```

Сборка и тесты:
```bash
./scripts/build_emulator.sh
./scripts/build_core.sh nes_qn 0x514a0000
./scripts/build_gba.sh
./scripts/test_core.sh out/cores_nes_qn/nes_qn.so /path/to/game.nes 300
```

Результаты находятся в out/. Для ядра обязательны статус валидатора ПРИНЯТО и успешный прогон тестовой ROM.

## Что где находится
- toolchain_T40.zip.part00..02 — T40/ActSDK; scripts/setup.sh восстанавливает toolchain/T40_new.
- jellix_build_kit_light.zip — дополнительные исходники и core build tools; setup.sh добавляет их в cores/source_all.
- emulator/ — исходники emulator.app.
- cores/source_all/ — JX ABI, manifests, ядра, host-тесты и инструменты сборки.
- scripts/ — подготовка, сборка .app/.so, тестовый запуск.
- tools/*.c — исходники mipsrun и stockrun.
- prebuilt/ — эталонные бинарники, не редактировать вместо исходников.
- docs/HANDBOOK_RU.md — архитектура, ABI и замеры; docs/DEVELOPMENT_RU.md — практическое руководство.

## Сборка
Для .so создайте manifest в cores/source_all/manifests/ по образцу существующих файлов, укажите исходники, include/defines, DATA_ADDR и лимиты. Запускайте scripts/build_core.sh ИМЯ DATA_ADDR. Для GBA есть scripts/build_gba.sh.

Для .app используйте scripts/build_emulator.sh как проверенный пример вызова t40m.py. Для отдельного приложения задайте реальные исходники, свободный адрес загрузки, include-пути и SDK-библиотеки. Не копируйте адрес emulator.app вслепую.

Подробные команды, ABI, проверки и ограничения — в docs/DEVELOPMENT_RU.md.

## Инструменты ПК
- mipsrun — исполняет MIPS .so с ROM, выдаёт хэш кадров и инструкции/кадр.
- stockrun — отдельный runner для штатного plugin ABI; требует реальный stock plugin.
- validate_so.py — проверяет формат, импорты/экспорты и лимиты .so.
- host regression — тестирует доступные переносимые модули.

## GitHub Actions
Actions → T40 toolchain + Jellix build → Run workflow. Artifact jellix-t40-build-results содержит сборки и логи. Текущий CI собирает emulator.app, NES QuickNES и GBA gpSP, проверяет mipsrun, host libc и QuickNES regression.

Ограничения CI: stockrun проверен компиляцией и --help, но не реальным stock .so; GBC host regression отсутствует без Walnut-CGB; полные SNES/MD host suites отсутствуют. Отсутствующий тест не считается пройденным.

## Важно
Инструменты не прошивают устройство и не меняют флэш. Прошивка — только вручную владельцем через Actions Video Product Tool (ADFU). Не публикуйте ROM/BIOS/закрытые SDK-компоненты без права на распространение.