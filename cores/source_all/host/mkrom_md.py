#!/usr/bin/env python3
"""Минимальный ROM Mega Drive для хост-теста: красный задний фон VDP, затем бесконечный цикл."""
import sys, struct
rom = bytearray(0x20000)
struct.pack_into(">II", rom, 0, 0x00FF0000, 0x00000200)           # SP, PC
for i in range(2, 64): struct.pack_into(">I", rom, i * 4, 0x00000200)
rom[0x100:0x110] = b"SEGA MEGA DRIVE "
rom[0x110:0x120] = b"(C)JLX 2026.DEC  "[:16]
rom[0x120:0x150] = b"JELLIX TEST ROM".ljust(0x30)
rom[0x150:0x180] = b"JELLIX TEST ROM".ljust(0x30)
rom[0x180:0x18E] = b"GM 00000000-00"
rom[0x190:0x1A0] = b"J               "
struct.pack_into(">IIII", rom, 0x1A0, 0, 0x1FFFF, 0x00FF0000, 0x00FFFFFF)
rom[0x1F0:0x1F3] = b"JUE"
code = bytes.fromhex("33FC814400C00004" "33FC870000C00004" "23FCC000000000C00004" "33FC000E00C00000" "60FE")
rom[0x200:0x200+len(code)] = code
open(sys.argv[1], "wb").write(rom)
