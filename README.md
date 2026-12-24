# Jellix-T40

Публичный репозиторий для проверки и запуска Actions T40 toolchain и сборки Jellix под PowKiddy X350/C350 (ATS3603).

## GitHub Actions

Workflow **T40 toolchain validation** запускается вручную через Actions → T40 toolchain validation → Run workflow, а также при изменении workflow/toolchain.

Runner: Ubuntu 22.04 x86-64. Проверяет архитектуру хоста, наличие компиляторов и исполняемых файлов, затем запускает `selftest.sh`, если архив уже размещён в репозитории.

## Размещение T40

Ожидается один из вариантов:
- `toolchain_T40.zip`
- три части `toolchain_T40.zip.part00`, `toolchain_T40.zip.part01`, `toolchain_T40.zip.part02`

Файлы нужно разместить в корне репозитория или адаптировать workflow под фактическую структуру. Не загружайте секреты и лицензионные ключи.

## Важно

Пока архив T40 не загружен в репозиторий, workflow проверяет только удалённый runner и окружение. Успешный запуск этой проверки не означает, что GCC 3.4.4 уже прошёл тест.
