#ifndef JX_DS_ROM_H
#define JX_DS_ROM_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define JX_DS_ROM_HEADER_SIZE 0x160u

typedef struct {
    char title[13];
    char game_code[5];
    uint8_t unit_code;
    uint8_t device_capacity;
    uint32_t arm9_offset, arm9_entry, arm9_load, arm9_size;
    uint32_t arm7_offset, arm7_entry, arm7_load, arm7_size;
    uint32_t fnt_offset, fnt_size;
    uint32_t fat_offset, fat_size;
    uint32_t banner_offset;
} jx_ds_rom_info;

typedef enum {
    JX_DS_ROM_OK = 0,
    JX_DS_ROM_NULL = -1,
    JX_DS_ROM_SHORT = -2,
    JX_DS_ROM_BAD_ARM9 = -3,
    JX_DS_ROM_BAD_ARM7 = -4,
    JX_DS_ROM_BAD_FNT = -5,
    JX_DS_ROM_BAD_FAT = -6,
    JX_DS_ROM_BAD_BANNER = -7
} jx_ds_rom_result;

/* Parses the standard NDS header and validates all non-empty file regions.
 * Does not verify the Nintendo logo/header CRC or guarantee the ROM is bootable. */
jx_ds_rom_result jx_ds_rom_parse(const uint8_t *rom, size_t size, jx_ds_rom_info *out);

/* Copies both executable images into caller-owned staging buffers. No allocation.
 * On failure, neither destination is modified and output sizes remain zero. */
jx_ds_rom_result jx_ds_rom_extract_code(const uint8_t *rom, size_t rom_size,
    uint8_t *arm9_dst, size_t arm9_cap, size_t *arm9_written,
    uint8_t *arm7_dst, size_t arm7_cap, size_t *arm7_written);

#ifdef __cplusplus
}
#endif
#endif
