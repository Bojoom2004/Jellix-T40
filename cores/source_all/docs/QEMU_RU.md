# Сборка в песочнице ассистента через qemu-i386 (user-mode)

Работает [ПРОВЕРЕНО в песочнице]: `qemu-i386` 8.2.5 для aarch64 запускает i386-тулчейн SDE 06.61 (sde-gcc/sde-g++ 3.4.4, sde-ld, sde-as).
Два препятствия и их решение (оба учтены в `tools/qemu_build.sh` и `patch_t40.py`):
1. **EOVERFLOW** («Value too large for defined data type») — i386-программы не переваривают 64-битные inode файловой системы /mnt/workspace. Решение: T40 и исходники копируются на tmpfs (/tmp/jxq), результаты копируются назад.
2. **Драйвер gcc сам запускает cc1/as/collect2** обычным exec, а i386-бинарник без binfmt не стартует. Решение: `t40m.py` при `T40_QEMU=…` делает каталог скриптов-обёрток (cc1, cc1plus, collect2, as, ld) и передаёт его в `-B`.
Запуск: `JX_QEMU=/путь/qemu-i386 JX_T40_0=/путь/T40_tool tools/qemu_build.sh nes|nes_qn|gb`.
На вашей WSL это не нужно: там тот же `build_manifest.sh` работает напрямую (без T40_QEMU, как раньше).
Ограничение: это только КОМПИЛЯЦИЯ и ЛИНКОВКА. Запускать MIPS-код (.so) здесь нечем: есть только qemu-i386, qemu-mipsel нет.
