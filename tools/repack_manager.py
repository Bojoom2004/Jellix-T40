#!/usr/bin/env python3
"""Rebuild the stock packed manager.app as a normal uncompressed ELF and patch its launcher path."""
from __future__ import annotations
import argparse
import hashlib
import struct
import urllib.request
from pathlib import Path
import zlib

BASE = "https://raw.githubusercontent.com/Bojoom2004/Jellix-So/main/"
OLD = b"/mnt/diska/apps/launcher/launcher.app\0"
NEW = b"/mnt/card/jellix/launcher.app\0"
ELF_HDR = "<16sHHIIIIIHHHHHH"
PHDR = "<IIIIIIII"
SHDR = "<IIIIIIIIII"
SHT_NOBITS = 8

def fetch(name: str) -> bytes:
    with urllib.request.urlopen(BASE + name, timeout=60) as response:
        return response.read()

def align(value: int, alignment: int) -> int:
    alignment = max(1, alignment)
    return (value + alignment - 1) & ~(alignment - 1)

def c_array(name: str, data: bytes) -> str:
    lines = [f"const unsigned char {name}[] = {{"]
    for i in range(0, len(data), 12):
        lines.append("    " + ", ".join(f"0x{x:02x}" for x in data[i:i+12]) + ",")
    lines.append("};")
    lines.append(f"const unsigned int {name}_size = sizeof({name});")
    return "\n".join(lines)

def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default="out/manager")
    args = ap.parse_args()
    outdir = Path(args.out)
    outdir.mkdir(parents=True, exist_ok=True)

    packed = fetch("manager.app")
    mem_reference = fetch("manager.app.memimage_base_60000000.bin")
    hdr = struct.unpack_from(ELF_HDR, packed, 0)
    (_, e_type, e_machine, e_version, e_entry, e_phoff, e_shoff, e_flags,
     e_ehsize, e_phentsize, e_phnum, e_shentsize, e_shnum, e_shstrndx) = hdr
    assert (e_type, e_machine, e_entry, e_flags) == (2, 8, 0x600019f0, 0x70001001)
    assert e_phnum == 2 and e_phentsize == struct.calcsize(PHDR)
    assert e_shentsize == struct.calcsize(SHDR) and e_shnum == 25

    phdrs = [struct.unpack_from(PHDR, packed, e_phoff + i*e_phentsize) for i in range(e_phnum)]
    shdrs = [list(struct.unpack_from(SHDR, packed, e_shoff + i*e_shentsize)) for i in range(e_shnum)]
    shstr = shdrs[e_shstrndx]
    shstr_data = packed[shstr[4]:shstr[4]+shstr[5]]
    def section_name(offset: int) -> str:
        end = shstr_data.find(b"\0", offset)
        return shstr_data[offset:end].decode("ascii", "replace")
    names = [section_name(s[0]) for s in shdrs]
    bcompr_index = names.index("__bcomprtab")
    checksum_index = names.index("__chksum")
    table = shdrs[bcompr_index]
    table_data = packed[table[4]:table[4]+table[5]]
    assert len(table_data) == 64
    blocks = list(struct.iter_unpack("<4I", table_data))
    base_addr = min(x[0] for x in blocks)
    end_addr = max(x[0] + x[2] for x in blocks)
    image = bytearray(end_addr - base_addr)
    for address, file_offset, unpacked_size, packed_size in blocks:
        compressed = packed[file_offset:file_offset+packed_size]
        assert len(compressed) == packed_size
        unpacked = zlib.decompress(compressed)
        assert len(unpacked) == unpacked_size
        start = address - base_addr
        image[start:start+unpacked_size] = unpacked

    assert bytes(image) == mem_reference, "reconstructed memory image differs from repository reference"
    assert len(OLD) == 38 and len(NEW) <= len(OLD)
    hits = [i for i in range(len(image)) if image.startswith(OLD, i)]
    assert hits == [0x24a4], f"expected one path at 0x24a4, got {hits}"
    image[hits[0]:hits[0]+len(OLD)] = NEW + bytes(len(OLD)-len(NEW))

    ph0, ph1 = phdrs
    assert ph0[0] == 1 and ph1[0] == 1
    assert ph0[1] == 0x80 and ph0[2] == base_addr
    assert ph0[4] == 0x2838 and ph0[5] == 0x2838
    assert ph1[1] == 0x28b8 and ph1[2] == 0x60003000
    assert ph1[4] == 0x34 and ph1[5] == 0x4c0
    assert image[0x2838:0x3000] == bytes(0x3000-0x2838)

    # Rebuild a conventional, uncompressed ELF. PT_LOAD bytes are restored at
    # their original file offsets; non-loadable sections are relocated after them.
    rebuilt = bytearray(0x80)
    rebuilt[:e_ehsize] = packed[:e_ehsize]
    rebuilt[e_phoff:e_phoff+e_phnum*e_phentsize] = packed[e_phoff:e_phoff+e_phnum*e_phentsize]
    rebuilt[ph0[1]:ph0[1]+ph0[4]] = image[:ph0[4]]
    data_start = ph1[2] - base_addr
    rebuilt[ph1[1]:ph1[1]+ph1[4]] = image[data_start:data_start+ph1[4]]

    # Keep original section indices (including .reginfo needed by MIPS tools),
    # but drop the two packer-only sections at the end of the section table.
    new_shdrs = [s[:] for s in shdrs[:bcompr_index]]
    assert bcompr_index == 23 and checksum_index == 24
    for index in range(8, 23):
        s = new_shdrs[index]
        sh_type, sh_size, sh_align = s[1], s[5], s[8]
        if sh_type != SHT_NOBITS and sh_size:
            new_offset = align(len(rebuilt), sh_align)
            rebuilt.extend(bytes(new_offset-len(rebuilt)))
            old_offset = s[4]
            raw = packed[old_offset:old_offset+sh_size]
            assert len(raw) == sh_size, names[index]
            rebuilt.extend(raw)
            s[4] = new_offset
        else:
            s[4] = align(len(rebuilt), sh_align)

    shoff_new = align(len(rebuilt), 4)
    rebuilt.extend(bytes(shoff_new-len(rebuilt)))
    for s in new_shdrs:
        rebuilt.extend(struct.pack(SHDR, *s))

    struct.pack_into("<I", rebuilt, 32, shoff_new)
    struct.pack_into("<HHH", rebuilt, 46, e_shentsize, len(new_shdrs), e_shstrndx)

    # Structural checks: the reconstructed PT_LOAD bytes must match the patched image.
    assert rebuilt[ph0[1]:ph0[1]+ph0[4]] == image[:ph0[4]]
    assert rebuilt[ph1[1]:ph1[1]+ph1[4]] == image[data_start:data_start+ph1[4]]
    assert rebuilt[0x80+0x24a4:0x80+0x24a4+len(NEW)] == NEW
    assert b"__bcomprtab" not in rebuilt[shoff_new:]
    assert b"__chksum" not in rebuilt[shoff_new:]

    original_path = outdir / "manager_original.bin"
    patched_path = outdir / "manager_patched.app"
    blob_path = outdir / "manager_patched_blob.c"
    original_path.write_bytes(packed)
    patched_path.write_bytes(rebuilt)
    blob = (
        '#include <stddef.h>\n'
        + c_array("manager_original_blob", packed) + "\n"
        + c_array("manager_patched_blob", bytes(rebuilt)) + "\n"
    )
    blob_path.write_text(blob, encoding="ascii")

    print("ORIGINAL_SIZE", len(packed))
    print("ORIGINAL_SHA256", hashlib.sha256(packed).hexdigest())
    print("PATCHED_SIZE", len(rebuilt))
    print("PATCHED_SHA256", hashlib.sha256(rebuilt).hexdigest())
    print("PATCHED_ELF", "ELF32 little-endian MIPS executable, uncompressed")
    print("ENTRY", hex(e_entry), "FLAGS", hex(e_flags), "PATH_OFFSET", hex(0x80+0x24a4))
    print("PT_LOAD0", hex(ph0[2]), hex(ph0[4]), "PT_LOAD1", hex(ph1[2]), hex(ph1[4]), hex(ph1[5]))
    print("BLOB_C_SIZE", len(blob.encode("ascii")))
    print("RESULT", patched_path)

if __name__ == "__main__":
    main()
