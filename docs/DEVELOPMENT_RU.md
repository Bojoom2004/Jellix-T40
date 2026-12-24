# Практическое руководство по полному циклу T40

Все команды запускаются из корня репозитория в Linux x86-64 или WSL2 Ubuntu 22.04.

## 1. Подготовка
```bash
sudo dpkg --add-architecture i386
sudo apt-get update
sudo apt-get install -y build-essential gcc g++ make python3 unzip zip file libc6-i386 libstdc++6:i386 zlib1g:i386
bash scripts/setup.sh
test -f toolchain/T40_new/scripts/t40m.py
test -f cores/source_all/tools/build_lr_local.sh
```
setup.sh объединяет три части T40 ZIP, проверяет архив и распаковывает его; затем извлекает недостающие core build tools/исходники из light kit. Повторный запуск безопасен: существующие файлы не перезаписываются.

## 2. Сборка emulator.app
```bash
./scripts/build_emulator.sh
file out/emulator/emulator.app
```
Другой каталог вывода: ./scripts/build_emulator.sh /tmp/app-build. Скрипт — проверенный пример параметров t40m.py, включая sound_api. Для собственного приложения общая форма:
```bash
cd toolchain/T40_new
python3 scripts/t40m.py source1.c source2.c --type app --vaddr FREE_VADDR --name APP_NAME -I include_dir --out output_dir --cflag=-std=gnu99 -D JX_TARGET_ACT
```
Это шаблон: подставьте исходники, реальные include-каталоги, точку входа и SDK-библиотеки. Приложения с audiout_* требуют --with-sound. Адрес 0x68800000 относится к текущему emulator.app и не универсален.

## 3. Сборка .so
Изучите cores/source_all/manifests/*.conf. Manifest задаёт имя, исходники (SRCS/CPP_SRCS), include-пути, defines, адрес .data и лимиты секций.
```bash
./scripts/build_core.sh nes_qn 0x514a0000
./scripts/build_gba.sh
./scripts/build_gba.sh 0x514c6000
```
Формат build_core.sh: ИМЯ DATA_ADDR. Адрес .data должен быть выровнен на 0x1000 и не перекрывать .text. Если линкер сообщает overlap, подберите адрес по фактическому размеру секций. Выход: out/cores_ИМЯ/ИМЯ.so. Принимать ядро можно только при результате валидатора ПРИНЯТО; сохраните validate.txt и полный лог.

Для своего ядра создайте новый manifest по образцу ближайшего ядра. Не меняйте JX ABI без синхронного изменения хоста. Обязательный экспорт — jx_core_get_api; таблица API и точные сигнатуры определены в emulator/core/jx_core.h. Дополнительные экспорты (options, SRAM, frame_new, skip_next) необязательны и должны быть добавлены в export-файл.

Для libretro адаптера изучите cores/source_all/core/jx_libretro.c, cores/source_all/core/jx_export_lr.c, SETTINGS_RU.md и manifests/snes.conf. Не всякое libretro ядро собирается автоматически: нужны исходники, совместимые зависимости и адаптация памяти/файлов/видео/аудио.

## 4. Прогон .so на ПК
```bash
NOKEYS=1 ./tools/mipsrun out/cores_nes_qn/nes_qn.so /path/to/game.nes 300 -
./scripts/test_core.sh out/cores_nes_qn/nes_qn.so /path/to/game.nes 300
```
Смотрите hash кадров, instructions per frame, heap peak/mem_needed и ошибки исполнения. Сравнивайте хэш только при одинаковых ROM, числе кадров и параметрах. Для оптимизаций сохраните baseline.

## 5. Host regression и валидатор
```bash
bash cores/source_all/host/run_host_tests.sh libc
bash cores/source_all/host/run_host_tests.sh nes_qn
```
Запускайте только тесты, для которых присутствуют все исходники. На текущем наборе отсутствует Walnut-CGB; часть SNES/MD host suites требует upstream исходников, которых нет в поставке. Отсутствие теста не является PASS.

Валидатор запускается сборочным процессом. Для CLI используйте python3 cores/source_all/tools/validate_so.py --help и аргументы, соответствующие вашему manifest. Предупреждения об отдельных MIPS-инструкциях рассматривайте отдельно от итогового статуса и фактической совместимости.

## 6. stockrun
```bash
gcc -O2 -Wall -Wextra tools/stockrun.c -o out/stockrun
./out/stockrun --help
```
stockrun предназначен для штатных плагинов с отдельным ABI, а не для JX/libretro .so. Реальный тест требует оригинальный совместимый stock plugin и ROM. Проверка --help подтверждает только работоспособность host-утилиты.

## 7. Сборка host-инструментов
```bash
mkdir -p out/tools
gcc -O2 -Wall -Wextra tools/mipsrun.c -o out/tools/mipsrun
gcc -O2 -Wall -Wextra tools/stockrun.c -o out/tools/stockrun
file out/tools/mipsrun out/tools/stockrun
```
Исходники — tools/mipsrun.c и tools/stockrun.c. Не используйте бинарники, собранные для другой host-архитектуры.

## 8. Чек-лист перед публикацией
1. Измените исходники и manifest.
2. Выполните чистую сборку в out/.
3. Убедитесь, что валидатор вывел ПРИНЯТО.
4. Запустите ROM через mipsrun, сохраните хэш и лог.
5. Запустите доступные host regression tests.
6. Проверьте формат, архитектуру, секции и экспорты.
7. Соберите .app и проверьте наличие файла.
8. На приставке отдельно проверьте загрузку, видео, звук, ввод, сохранения и стабильность.
9. В релизе укажите проверенные и непроверенные пункты. Скорость на ПК не доказывает производительность на ATS3603.

## 9. GitHub Actions
Actions → T40 toolchain + Jellix build → Run workflow. Скачайте artifact jellix-t40-build-results. Текущий workflow собирает emulator.app, NES QuickNES и GBA gpSP, компилирует mipsrun/stockrun, запускает NES ROM через mipsrun и доступные host regression suites.

Ограничения: stockrun не проверен на реальном stock plugin; GBC тесты недоступны без Walnut-CGB; SNES/MD host suites не запускаются без полных upstream host исходников.

## 10. Платформенные ограничения и безопасность
Цель — MIPS32r2 24KEc, little-endian o32, soft-float, без FPU и DSP ASE. Избегайте float/double, неподдерживаемых ASE и зависимости от desktop libc. Используйте ActSDK stubs и JX runtime.

Ни одна команда комплекта не прошивает устройство. Изменение прошивки — только отдельная ручная операция владельца через Actions Video Product Tool (ADFU).