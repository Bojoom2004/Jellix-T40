/* Ядро Game Boy + Game Boy Color для Jellix (jx_core ABI v1) на базе Walnut-CGB (MIT).
 *
 * Отличия от jx_core_gb.c (Peanut-GB):
 *   - настоящий режим CGB (палитры, 2 банка VRAM, 8 банков WRAM, HDMA, двойная скорость);
 *   - игры «только для CGB» (0x143 == 0xC0) больше не отклоняются;
 *   - быстрый «dual-fetch» диспетчер CPU (gb_run_frame_dualfetch);
 *   - нет setjmp/longjmp (на прошивке нет libc): ошибка эмуляции останавливает ядро флагом;
 *   - ни одной операции float/double, ни одного malloc, ни одного libc-импорта;
 *   - все обращения к ROM шире байта — по выровненным адресам, иначе побайтово.
 * Экспорт для лаунчера: jx_core_get_api, jx_core_gb_sram, jx_core_gb_load_sram (как у остальных ядер).
 */
#include "jx_core_gb.h"          /* JX_GB_W/H, JX_GB_MAX_ROM, JX_GB_MAX_CART_RAM, прототипы доп. функций */
#include "jx_log.h"
#include "jx.h"
#include <string.h>

#ifdef JX_CORE_BUILD_SO
# include <ucos/dlfcn.h>     /* SDK-заголовки — ДО Walnut (см. комментарий про bool в walnut_cgb.h) */
#endif
#define ENABLE_SOUND 1
#define ENABLE_LCD 1
#define WALNUT_GB_12_COLOUR 1
#define WALNUT_FULL_GBC_SUPPORT 1
#define WALNUT_GB_USE_INTRINSICS 0          /* __builtin_*_overflow в GCC 3.4 нет — используется обычный код */
/* GCC 3.4.4: __builtin_unreachable нет; __builtin_expect есть. После gb_error() ядро и так остановлено. */
#define WGB_UNREACHABLE() do { } while (0)
#if defined(__GNUC__)
# define WGB_LIKELY(x)   __builtin_expect(!!(x), 1)
# define WGB_UNLIKELY(x) __builtin_expect(!!(x), 0)
#endif
#ifdef JX_TARGET_ACT
# define JX_CORE_NO_LIBC 1
#endif

#include "../third_party/minigb-apu/minigb_apu.h"
/* Walnut вызывает эти две функции для регистров 0xFF10..0xFF3F; определены ниже (нужен контекст ядра). */
static uint8_t audio_read(uint16_t addr);
static void audio_write(uint16_t addr, uint8_t val);
#include "../third_party/walnut-cgb/walnut_cgb.h"

#define JX_RGB565(r,g,b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))
#define JX_GB_ALIGN 16u
#define FREQ_INC_REF_JX (AUDIO_SAMPLE_RATE * 105u)

typedef struct {
    struct gb_s gb;
    const uint8_t *rom;
    size_t rom_size;
    size_t ram_size;              /* размер SRAM картриджа (0, если нет) */
    uint32_t rom_id;              /* отпечаток ROM, чтобы не загрузить состояние чужой игры */
    const jx_core_env *env;
    uint8_t loaded, dead;
    struct minigb_apu_ctx apu;
    int16_t abuf[AUDIO_SAMPLES_TOTAL];
    uint16_t a_pos, a_cnt;
    uint16_t lut[256];            /* DMG: байт пикселя Walnut -> RGB565 (собирается при boot и смене палитры) */
    uint16_t fb[JX_GB_W * JX_GB_H];
    uint8_t cram[JX_GB_MAX_CART_RAM];
} jx_gbc;

static jx_gbc *g;
static uint16_t s_pal[12];        /* порядок плоскостей: BG[0..3], OBJ0[4..7], OBJ1[8..11] */
/* Таблица из jx_core_gb.c; строка = три плоскости {BG, OBJ0, OBJ1} (см. комментарий ниже). */
static const uint16_t s_palettes[8][12] = {
    {0xE7F7,0xB6D3,0x5D6A,0x1024, 0xFFFF,0xC618,0x8410,0x0000, 0xFFFF,0xFBE0,0xA145,0x3000},
    {0xEFFF,0xA6DF,0x3D5B,0x1028, 0xFFFF,0x9EFF,0x3D7F,0x0810, 0xFFFF,0xF81F,0x8010,0x2008},
    {0xFFF7,0xF6B4,0xC2A0,0x4020, 0xFFFF,0xF800,0x9000,0x2000, 0xFFFF,0xFFE0,0xA500,0x4000},
    {0xF7FF,0xA6D7,0x4A8C,0x1020, 0xFFFF,0xD69A,0x8C51,0x2104, 0xFFFF,0xBDF7,0x6B4D,0x1082},
    {0xEFFF,0xB5EF,0x5ACB,0x18A3, 0xFFFF,0x07FF,0x03B0,0x0010, 0xFFFF,0xFBEF,0xA4C5,0x3102},
    {0xFFFF,0xCE79,0x8410,0x0000, 0xFFFF,0xAD55,0x5AEB,0x0000, 0xFFFF,0xF800,0x8800,0x2000},
    {0xFFF5,0xD6B2,0x8C48,0x3924, 0xFFFF,0xFD20,0xA400,0x4000, 0xFFFF,0xAFE5,0x5B20,0x1100},
    {0xE7FF,0x9F7F,0x4A5F,0x102F, 0xFFFF,0xF81F,0xA010,0x3008, 0xFFFF,0x07FF,0x0390,0x0010}
};
static void (*s_serial)(uint8_t);

static const jx_core_info s_info = {
    "Game Boy / Color", "gb|gbc", JX_GB_W, JX_GB_H, 60, AUDIO_SAMPLE_RATE, sizeof(jx_gbc) + JX_GB_ALIGN
};

/* ---------- журнал ---------- */
static void lg(int level, const char *msg) { if (g && g->env && g->env->log) g->env->log(level, msg); }
static void lg_hex(int level, const char *prefix, unsigned v) {
    char b[64]; size_t n = 0; static const char hx[] = "0123456789ABCDEF";
    while (prefix[n] && n < 48) { b[n] = prefix[n]; n++; }
    b[n++] = '0'; b[n++] = 'x';
    b[n++] = hx[(v >> 12) & 15]; b[n++] = hx[(v >> 8) & 15]; b[n++] = hx[(v >> 4) & 15]; b[n++] = hx[v & 15];
    b[n] = 0; lg(level, b);
}

/* ---------- обратные вызовы Walnut ---------- */
static uint8_t cb_rom_read(struct gb_s *gb, const uint_fast32_t addr) {
    const jx_gbc *s = (const jx_gbc *)gb->direct.priv;
    return addr < s->rom_size ? s->rom[addr] : 0xFF;
}
static uint16_t cb_rom_read16(struct gb_s *gb, const uint_fast32_t addr) {
    const jx_gbc *s = (const jx_gbc *)gb->direct.priv;
    const uint8_t *p;
    if (WGB_UNLIKELY(addr + 2u > s->rom_size)) {
        return (uint16_t)(cb_rom_read(gb, addr) | ((uint16_t)cb_rom_read(gb, addr + 1u) << 8));
    }
    p = s->rom + addr;
    if (((uintptr_t)p & 1u) == 0) return *(const uint16_t *)p;           /* выровнено: один lhu */
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));                     /* иначе MIPS бросил бы исключение */
}
static uint32_t cb_rom_read32(struct gb_s *gb, const uint_fast32_t addr) {
    const jx_gbc *s = (const jx_gbc *)gb->direct.priv;
    const uint8_t *p;
    if (WGB_UNLIKELY(addr + 4u > s->rom_size)) {
        return (uint32_t)cb_rom_read16(gb, addr) | ((uint32_t)cb_rom_read16(gb, addr + 2u) << 16);
    }
    p = s->rom + addr;
    if (((uintptr_t)p & 3u) == 0) return *(const uint32_t *)p;
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint8_t cb_ram_read(struct gb_s *gb, const uint_fast32_t addr) {
    const jx_gbc *s = (const jx_gbc *)gb->direct.priv;
    return addr < s->ram_size ? s->cram[addr] : 0xFF;
}
static void cb_ram_write(struct gb_s *gb, const uint_fast32_t addr, const uint8_t val) {
    jx_gbc *s = (jx_gbc *)gb->direct.priv;
    if (addr < s->ram_size) s->cram[addr] = val;
}

/* DMG-игры: плоскости Walnut: биты 5..4 = 0 -> OBJ0, 1 -> OBJ1, 2 -> BG. Плоскость в s_pal: BG 0, OBJ0 1, OBJ1 2. */
static void build_lut(jx_gbc *s) {
    unsigned i;
    for (i = 0; i < 256u; i++) {
        unsigned layer = (i >> 4) & 3u, plane = layer == 2u ? 0u : (layer == 0u ? 1u : 2u);
        if (layer == 3u) plane = 0u;
        s->lut[i] = s_pal[plane * 4u + (i & 3u)];
    }
}

static void cb_lcd_line(struct gb_s *gb, const uint8_t *px, const uint_fast8_t line) {
    jx_gbc *s = (jx_gbc *)gb->direct.priv;
    uint16_t *d; int i;
    if (line >= JX_GB_H) return;
    d = s->fb + (size_t)line * JX_GB_W;
    if (gb->cgb.cgbMode) {
        const uint16_t *fp = gb->cgb.fixPalette;                 /* уже RGB565 */
        for (i = 0; i < JX_GB_W; i += 4) {
            d[i] = fp[px[i] & 0x3Fu]; d[i + 1] = fp[px[i + 1] & 0x3Fu];
            d[i + 2] = fp[px[i + 2] & 0x3Fu]; d[i + 3] = fp[px[i + 3] & 0x3Fu];
        }
    } else {
        const uint16_t *lut = s->lut;
        for (i = 0; i < JX_GB_W; i += 4) {
            d[i] = lut[px[i]]; d[i + 1] = lut[px[i + 1]]; d[i + 2] = lut[px[i + 2]]; d[i + 3] = lut[px[i + 3]];
        }
    }
}

/* Ошибка эмуляции: setjmp нет, поэтому помечаем ядро мёртвым и просим цикл кадра завершиться. */
static void cb_error(struct gb_s *gb, const enum gb_error_e e, const uint16_t addr) {
    jx_gbc *s = (jx_gbc *)gb->direct.priv;
    s->dead = 1;
    gb->gb_frame = 1;
    if (e == GB_INVALID_OPCODE) lg_hex(JX_LOG_ERROR, "GBC: invalid opcode at ", addr);
    else if (e == GB_INVALID_READ) lg_hex(JX_LOG_ERROR, "GBC: invalid read at ", addr);
    else if (e == GB_INVALID_WRITE) lg_hex(JX_LOG_ERROR, "GBC: invalid write at ", addr);
    else lg_hex(JX_LOG_ERROR, "GBC: emulation error at ", addr);
}
static void cb_serial_tx(struct gb_s *gb, const uint8_t tx) { (void)gb; if (s_serial) s_serial(tx); }
static enum gb_serial_rx_ret_e cb_serial_rx(struct gb_s *gb, uint8_t *rx) {
    (void)gb; (void)rx; return GB_SERIAL_RX_NO_CONNECTION;
}

/* ---------- звук ---------- */
static uint8_t audio_read(uint16_t addr) { return g ? minigb_apu_audio_read(&g->apu, addr) : 0xFF; }
static void audio_write(uint16_t addr, uint8_t val) { if (g) minigb_apu_audio_write(&g->apu, addr, val); }

/* ---------- запуск ---------- */
static uint32_t rom_fingerprint(const uint8_t *rom, size_t size) {
    uint32_t h = 2166136261u; size_t i;
    for (i = 0; i < size && i < 0x8000u; i++) { h ^= rom[i]; h *= 16777619u; }
    h ^= (uint32_t)size; h *= 16777619u;
    return h;
}
static void fb_fill(jx_gbc *s, uint16_t c) { size_t i; for (i = 0; i < (size_t)JX_GB_W * JX_GB_H; i++) s->fb[i] = c; }

static int boot(jx_gbc *s) {
    enum gb_init_error_e e;
    size_t ram = 0;
    memset(&s->gb, 0, sizeof s->gb);
    minigb_apu_audio_init(&s->apu);                    /* до gb_init: gb_reset пишет в регистры звука */
    s->a_pos = 0; s->a_cnt = 0;
    e = gb_init(&s->gb, cb_rom_read, cb_rom_read16, cb_rom_read32, cb_ram_read, cb_ram_write, cb_error, s);
    if (e != GB_INIT_NO_ERROR) {
        lg(JX_LOG_ERROR, e == GB_INIT_CARTRIDGE_UNSUPPORTED ? "GBC: unsupported cartridge type"
                                                              : "GBC: bad header checksum");
        return -1;
    }
    { uint8_t id = (uint8_t)(gb_colour_hash(&s->gb) & 7u); memcpy(s_pal, s_palettes[id], sizeof s_pal); }
    build_lut(s);
    gb_init_lcd(&s->gb, cb_lcd_line);
    if (s_serial) gb_init_serial(&s->gb, cb_serial_tx, cb_serial_rx);
    if (gb_get_save_size_s(&s->gb, &ram) != 0 || ram > JX_GB_MAX_CART_RAM) ram = 0;
    s->ram_size = ram;
    s->dead = 0;
    fb_fill(s, s->gb.cgb.cgbMode ? (uint16_t)0xFFFF : s_pal[0]);
    return 0;
}

/* ---------- API ---------- */
static const jx_core_info *api_info(void) { return &s_info; }

static int api_init(const jx_core_env *env, void *mem, size_t mem_size) {
    uintptr_t a; size_t pad;
    if (!mem) return -1;
    a = (uintptr_t)mem;
    pad = (JX_GB_ALIGN - (size_t)(a & (JX_GB_ALIGN - 1u))) & (JX_GB_ALIGN - 1u);
    if (mem_size < pad + sizeof(jx_gbc)) return -1;
    g = (jx_gbc *)((uint8_t *)mem + pad);
    memset(g, 0, sizeof *g);
    g->env = env;
    return 0;
}

static int api_load(const uint8_t *rom, size_t size, const char *path) {
    (void)path;
    if (!g) return -1;
    g->loaded = 0; g->dead = 0; g->rom = NULL; g->rom_size = 0; g->ram_size = 0;
    if (!rom || size < 0x150u || size > JX_GB_MAX_ROM) { lg(JX_LOG_ERROR, "GBC: bad ROM size"); return -1; }
    /* Walnut индексирует таблицы байтами заголовка без проверки: 0x148 -> 9 значений, 0x149 -> 6. */
    if (rom[0x148] > 8 || rom[0x149] > 5) { lg(JX_LOG_ERROR, "GBC: bad ROM/RAM size code"); return -1; }
    memset(g->cram, 0, sizeof g->cram);
    g->rom = rom; g->rom_size = size;
    g->rom_id = rom_fingerprint(rom, size);
    if (boot(g) != 0) { g->rom = NULL; g->rom_size = 0; return -1; }
    g->loaded = 1;
    lg(JX_LOG_INFO, g->gb.cgb.cgbMode ? "GBC: CGB mode" : "GBC: DMG mode (12-colour palette)");
    return 0;
}

static void api_reset(void) {
    if (!g || !g->loaded) return;
    if (boot(g) != 0) g->loaded = 0;
}

static uint8_t joypad_from_mask(uint16_t m) {
    uint8_t j = 0xFF;
    if (m & JX_BIT(JX_A))      j &= (uint8_t)~JOYPAD_A;
    if (m & JX_BIT(JX_B))      j &= (uint8_t)~JOYPAD_B;
    if (m & JX_BIT(JX_SELECT)) j &= (uint8_t)~JOYPAD_SELECT;
    if (m & JX_BIT(JX_START))  j &= (uint8_t)~JOYPAD_START;
    if (m & JX_BIT(JX_RIGHT))  j &= (uint8_t)~JOYPAD_RIGHT;
    if (m & JX_BIT(JX_LEFT))   j &= (uint8_t)~JOYPAD_LEFT;
    if (m & JX_BIT(JX_UP))     j &= (uint8_t)~JOYPAD_UP;
    if (m & JX_BIT(JX_DOWN))   j &= (uint8_t)~JOYPAD_DOWN;
    return j;
}

static void api_run_frame(uint16_t buttons) {
    if (!g || !g->loaded || g->dead) return;
    g->gb.direct.joypad = joypad_from_mask(buttons);
#ifdef JX_GBC_SINGLE_FETCH
    gb_run_frame(&g->gb);                 /* исходный 8-битный диспетчер (для сравнения и отладки) */
#else
    gb_run_frame_dualfetch(&g->gb);
#endif
    if (g->dead) return;
    minigb_apu_audio_callback(&g->apu, g->abuf);
    g->a_pos = 0; g->a_cnt = AUDIO_SAMPLES;
    if (!(g->gb.hram_io[IO_LCDC] & LCDC_ENABLE)) fb_fill(g, g->gb.cgb.cgbMode ? (uint16_t)0xFFFF : s_pal[0]);
}

static const uint16_t *api_video(int *w, int *h, int *stride) {
    if (!g || !g->loaded) return NULL;
    if (w) *w = JX_GB_W;
    if (h) *h = JX_GB_H;
    if (stride) *stride = JX_GB_W;
    return g->fb;
}

static size_t api_audio(int16_t *out, size_t max_pairs) {
    size_t n, i;
    if (!g || !g->loaded || g->dead || !out || max_pairs == 0) return 0;
    n = (size_t)(g->a_cnt - g->a_pos);
    if (n > max_pairs) n = max_pairs;
    for (i = 0; i < n * 2u; i++) out[i] = g->abuf[(size_t)g->a_pos * 2u + i];
    g->a_pos = (uint16_t)(g->a_pos + n);
    return n;
}

/* ---------- состояния ----------
 * "JGC1" | u32 длина тела | u32 отпечаток ROM | u32 CRC32 тела | тело. Все числа little-endian фиксированной
 * ширины (ПК и устройство совместимы). Тело: CPU 12 | флаги 1 | MBC 5 | RTC 10 | счётчики 24 | экран 14 |
 * CGB 276 | WRAM | VRAM | OAM 160 | HRAM/IO 256 | APU 278 | SRAM. Формат НЕ совместим с JGB2 (ядро Peanut). */
#define ST_HDR 16u
#define APU_CH 57u
#define APU_ST (4u * APU_CH + 2u + AUDIO_MEM_SIZE)
#define CGB_ST 276u
#define ST_FIXED (12u + 1u + 5u + 10u + 24u + 14u + CGB_ST + WRAM_SIZE + VRAM_SIZE + OAM_SIZE + HRAM_IO_SIZE + APU_ST)
#define OFF_CGB (12u + 1u + 5u + 10u + 24u + 14u)
#define OFF_VRAM (OFF_CGB + CGB_ST + WRAM_SIZE)
#define OFF_HRAM (OFF_VRAM + VRAM_SIZE + OAM_SIZE)
#define OFF_APU (OFF_HRAM + HRAM_IO_SIZE)

static void p16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void p32(uint8_t *p, uint32_t v) { p16(p, v); p16(p + 2, v >> 16); }
static uint32_t g16(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static uint32_t g32(const uint8_t *p) { return g16(p) | (g16(p + 2) << 16); }

static uint32_t crc32_of(const uint8_t *d, size_t n) {
    uint32_t c = 0xFFFFFFFFu; int k;
    while (n--) { c ^= *d++; for (k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u))); }
    return ~c;
}

/* Раскладка канала APU (57 байт) — та же, что у jx_core_gb.c. */
static void apu_save(const struct minigb_apu_ctx *a, uint8_t *p) {
    int i;
    for (i = 0; i < 4; i++) {
        const struct chan *c = &a->chans[i]; uint8_t *q = p + (size_t)i * APU_CH;
        q[0] = c->enabled; q[1] = c->powered; q[2] = c->on_left; q[3] = c->on_right; q[4] = c->volume; q[5] = c->volume_init;
        p16(q + 6, c->freq); p32(q + 8, c->freq_counter); p32(q + 12, c->freq_inc); p32(q + 16, (uint32_t)c->val);
        q[20] = c->len.load; q[21] = c->len.enabled; p32(q + 22, c->len.counter); p32(q + 26, c->len.inc);
        q[30] = c->env.step; q[31] = c->env.up; p32(q + 32, c->env.counter); p32(q + 36, c->env.inc);
        q[40] = c->sweep.rate; q[41] = c->sweep.shift; q[42] = c->sweep.down; p16(q + 43, c->sweep.freq);
        p32(q + 45, c->sweep.counter); p32(q + 49, c->sweep.inc);
        q[53] = q[54] = q[55] = q[56] = 0;
        if (i < 2) { q[53] = c->square.duty; q[54] = c->square.duty_counter; }
        else if (i == 2) { q[53] = c->wave.sample; }
        else { p16(q + 53, c->noise.lfsr_reg); q[55] = c->noise.lfsr_wide; q[56] = c->noise.lfsr_div; }
    }
    p[4 * APU_CH] = (uint8_t)a->vol_l; p[4 * APU_CH + 1] = (uint8_t)a->vol_r;
    memcpy(p + 4 * APU_CH + 2, a->audio_mem, AUDIO_MEM_SIZE);
}

static int apu_check(const uint8_t *p) {
    const uint32_t ref2 = 2u * (uint32_t)FREQ_INC_REF_JX;
    int i;
    for (i = 0; i < 4; i++) {
        const uint8_t *q = p + (size_t)i * APU_CH; int32_t val = (int32_t)g32(q + 16); uint32_t freq = g16(q + 6);
        if (q[0] > 1 || q[1] > 1 || q[2] > 1 || q[3] > 1) return -1;
        if (q[4] > (i == 2 ? 3u : 15u) || q[5] > (i == 2 ? 3u : 15u)) return -1;
        if (i == 3 ? freq > 15u : (q[0] && q[1] && freq > 2047u)) return -1;
        if (g32(q + 8) > ref2 || g32(q + 12) > 200000000u) return -1;
        if (i == 2 ? (val < 0 || val > 31) : (val < -273 || val > 273)) return -1;
        if (q[20] > (i == 2 ? 255u : 63u) || g32(q + 22) > ref2 || g32(q + 26) > 26880u) return -1;
        if (q[30] > 7 || g32(q + 32) > ref2 || g32(q + 36) > 6720u) return -1;
        if (q[40] > 7 || q[41] > 7 || g32(q + 45) > ref2 || g32(q + 49) > 13440u) return -1;
        if (i < 2 && q[54] > 7) return -1;
        if (i == 2 && q[53] > 15) return -1;
        if (i == 3 && (q[55] > 1 || q[56] > 7)) return -1;
    }
    if (p[4 * APU_CH] > 7 || p[4 * APU_CH + 1] > 7) return -1;
    return 0;
}

static void apu_load(struct minigb_apu_ctx *a, const uint8_t *p) {
    int i;
    for (i = 0; i < 4; i++) {
        struct chan *c = &a->chans[i]; const uint8_t *q = p + (size_t)i * APU_CH;
        memset(c, 0, sizeof *c);
        c->enabled = q[0]; c->powered = q[1]; c->on_left = q[2]; c->on_right = q[3]; c->volume = q[4]; c->volume_init = q[5];
        c->freq = (uint16_t)g16(q + 6); c->freq_counter = g32(q + 8); c->freq_inc = g32(q + 12); c->val = (int32_t)g32(q + 16);
        c->len.load = q[20]; c->len.enabled = q[21]; c->len.counter = g32(q + 22); c->len.inc = g32(q + 26);
        c->env.step = q[30]; c->env.up = q[31]; c->env.counter = g32(q + 32); c->env.inc = g32(q + 36);
        c->sweep.rate = q[40]; c->sweep.shift = q[41]; c->sweep.down = q[42]; c->sweep.freq = (uint16_t)g16(q + 43);
        c->sweep.counter = g32(q + 45); c->sweep.inc = g32(q + 49);
        if (i < 2) { c->square.duty = q[53]; c->square.duty_counter = q[54]; }
        else if (i == 2) { c->wave.sample = q[53]; }
        else { c->noise.lfsr_reg = (uint16_t)g16(q + 53); c->noise.lfsr_wide = q[55]; c->noise.lfsr_div = q[56]; }
    }
    a->vol_l = p[4 * APU_CH]; a->vol_r = p[4 * APU_CH + 1];
    memcpy(a->audio_mem, p + 4 * APU_CH + 2, AUDIO_MEM_SIZE);
}

static size_t api_state_size(void) {
    if (!g || !g->loaded) return 0;
    return ST_HDR + ST_FIXED + g->ram_size;
}

static int api_state_save(uint8_t *buf, size_t cap) {
    const struct gb_s *b; uint8_t *p; size_t need; int i;
    if (!g || !g->loaded || g->dead || !buf) return -1;
    need = api_state_size();
    if (cap < need) return -1;
    b = &g->gb; p = buf + ST_HDR;
    *p++ = b->cpu_reg.a; *p++ = (uint8_t)(b->cpu_reg.f.reg & 0xF0u);
    p16(p, b->cpu_reg.bc.reg); p += 2; p16(p, b->cpu_reg.de.reg); p += 2; p16(p, b->cpu_reg.hl.reg); p += 2;
    p16(p, b->cpu_reg.sp.reg); p += 2; p16(p, b->cpu_reg.pc.reg); p += 2;
    *p++ = (uint8_t)((b->gb_halt ? 1 : 0) | (b->gb_ime ? 2 : 0) | (b->lcd_blank ? 4 : 0) | (b->gb_frame ? 8 : 0));
    p16(p, b->selected_rom_bank); p += 2; *p++ = b->cart_ram_bank; *p++ = b->enable_cart_ram; *p++ = b->cart_mode_select;
    memcpy(p, b->rtc_latched.bytes, 5); p += 5; memcpy(p, b->rtc_real.bytes, 5); p += 5;
    p32(p, (uint32_t)b->counter.lcd_count); p += 4;    p32(p, (uint32_t)b->counter.div_count); p += 4;
    p32(p, (uint32_t)b->counter.tima_count); p += 4;   p32(p, (uint32_t)b->counter.serial_count); p += 4;
    p32(p, (uint32_t)b->counter.rtc_count); p += 4;    p32(p, (uint32_t)b->counter.lcd_off_count); p += 4;
    *p++ = b->display.window_clear; *p++ = b->display.WY;
    memcpy(p, b->display.bg_palette, 4); p += 4; memcpy(p, b->display.sp_palette, 8); p += 8;
    /* CGB: 276 байт */
    *p++ = b->cgb.cgbMode; *p++ = b->cgb.doubleSpeed; *p++ = b->cgb.doubleSpeedPrep; *p++ = b->cgb.wramBank; *p++ = b->cgb.vramBank;
    p16(p, b->cgb.wramBankOffset); p += 2; p16(p, b->cgb.vramBankOffset); p += 2;
    for (i = 0; i < 0x40; i++) { p16(p, b->cgb.fixPalette[i]); p += 2; }
    memcpy(p, b->cgb.OAMPalette, 0x40); p += 0x40; memcpy(p, b->cgb.BGPalette, 0x40); p += 0x40;
    *p++ = b->cgb.OAMPaletteID; *p++ = b->cgb.BGPaletteID; *p++ = b->cgb.OAMPaletteInc; *p++ = b->cgb.BGPaletteInc;
    *p++ = b->cgb.dmaActive; *p++ = b->cgb.dmaMode; *p++ = b->cgb.dmaSize;
    p16(p, b->cgb.dmaSource); p += 2; p16(p, b->cgb.dmaDest); p += 2;
    memcpy(p, b->wram, WRAM_SIZE); p += WRAM_SIZE; memcpy(p, b->vram, VRAM_SIZE); p += VRAM_SIZE;
    memcpy(p, b->oam, OAM_SIZE); p += OAM_SIZE;       memcpy(p, b->hram_io, HRAM_IO_SIZE); p += HRAM_IO_SIZE;
    apu_save(&g->apu, p); p += APU_ST;
    if (g->ram_size) memcpy(p, g->cram, g->ram_size);
    buf[0] = 'J'; buf[1] = 'G'; buf[2] = 'C'; buf[3] = '1';
    p32(buf + 4, (uint32_t)(need - ST_HDR)); p32(buf + 8, g->rom_id); p32(buf + 12, crc32_of(buf + ST_HDR, need - ST_HDR));
    return 0;
}

static int api_state_load(const uint8_t *buf, size_t size) {
    struct gb_s *b; const uint8_t *p, *c; size_t need; uint32_t v; int i; uint32_t wo, vo;
    if (!g || !g->loaded || !buf) return -1;
    need = api_state_size();
    if (size != need) return -1;
    if (buf[0] != 'J' || buf[1] != 'G' || buf[2] != 'C' || buf[3] != '1' || g32(buf + 4) != need - ST_HDR || g32(buf + 8) != g->rom_id) return -1;
    if (g32(buf + 12) != crc32_of(buf + ST_HDR, need - ST_HDR)) return -1;
    /* Проверка значений до применения: плохое состояние не должно ничего испортить и вывести за границы массивов. */
    p = buf + ST_HDR;
    c = p + OFF_CGB;
    if (p[12] & 0xE0u) return -1;                                   /* неизвестные флаги (бит 4 = mbc3O) */
    v = p[15];                                                      /* cart_ram_bank */
    if (v > 0x0Fu || (g->gb.mbc == 3 && v > 0x0Cu)) return -1;
    if (g32(p + 28) >= 1024u || g32(p + 32) >= 512u || g32(p + 36) >= 0x10000u || g32(p + 40) >= 8192u ||
        g32(p + 44) > 2u * 4194304u || g32(p + 48) >= 2u * 70224u) return -1;
    if (c[0] != g->gb.cgb.cgbMode || c[1] > 1 || c[2] > 1 || c[4] > 1) return -1;   /* режим CGB определяется ROM */
    wo = g16(c + 5); vo = g16(c + 7);
    if (!(wo == WRAM_0_ADDR || (wo >= WRAM_1_ADDR - (7u << 12) && wo <= WRAM_1_ADDR - (1u << 12) && ((WRAM_1_ADDR - wo) & 0xFFFu) == 0))) return -1;
    if (vo != VRAM_ADDR && vo != VRAM_ADDR - (1u << 13)) return -1;
    if (c[0] == 0 && (wo != WRAM_0_ADDR || vo != VRAM_ADDR)) return -1;
    if (c[5 + 4 + 128 + 128 + 0] >= 0x40 || c[5 + 4 + 128 + 128 + 1] >= 0x40 ||
        c[5 + 4 + 128 + 128 + 2] > 1 || c[5 + 4 + 128 + 128 + 3] > 1 ||
        c[5 + 4 + 128 + 128 + 4] > 1 || c[5 + 4 + 128 + 128 + 5] > 1 || c[5 + 4 + 128 + 128 + 6] > 128) return -1;
    if (p[OFF_HRAM + IO_LY] > 153u) return -1;
    if (apu_check(p + OFF_APU) != 0) return -1;
    /* применяем */
    b = &g->gb;
    b->cpu_reg.a = p[0]; b->cpu_reg.f.reg = (uint8_t)(p[1] & 0xF0u);
    b->cpu_reg.bc.reg = (uint16_t)g16(p + 2); b->cpu_reg.de.reg = (uint16_t)g16(p + 4);
    b->cpu_reg.hl.reg = (uint16_t)g16(p + 6); b->cpu_reg.sp.reg = (uint16_t)g16(p + 8);
    b->cpu_reg.pc.reg = (uint16_t)g16(p + 10);
    b->gb_halt = (p[12] & 1u) != 0; b->gb_ime = (p[12] & 2u) != 0; b->lcd_blank = (p[12] & 4u) != 0; b->gb_frame = (p[12] & 8u) != 0;
    b->selected_rom_bank = (uint16_t)g16(p + 13); b->cart_ram_bank = p[15]; b->enable_cart_ram = p[16]; b->cart_mode_select = p[17];
    memcpy(b->rtc_latched.bytes, p + 18, 5); memcpy(b->rtc_real.bytes, p + 23, 5);
    b->counter.lcd_count = g32(p + 28); b->counter.div_count = g32(p + 32); b->counter.tima_count = g32(p + 36);
    b->counter.serial_count = g32(p + 40); b->counter.rtc_count = g32(p + 44); b->counter.lcd_off_count = g32(p + 48);
    p += 52;
    b->display.window_clear = p[0]; b->display.WY = p[1];
    memcpy(b->display.bg_palette, p + 2, 4); memcpy(b->display.sp_palette, p + 6, 8); p += 14;
    b->cgb.doubleSpeed = p[1]; b->cgb.doubleSpeedPrep = p[2]; b->cgb.wramBank = p[3]; b->cgb.vramBank = p[4];
    b->cgb.wramBankOffset = (uint16_t)wo; b->cgb.vramBankOffset = (uint16_t)vo;
    p += 9;
    for (i = 0; i < 0x40; i++) { b->cgb.fixPalette[i] = (uint16_t)g16(p); p += 2; }
    memcpy(b->cgb.OAMPalette, p, 0x40); p += 0x40; memcpy(b->cgb.BGPalette, p, 0x40); p += 0x40;
    b->cgb.OAMPaletteID = p[0]; b->cgb.BGPaletteID = p[1]; b->cgb.OAMPaletteInc = p[2]; b->cgb.BGPaletteInc = p[3];
    b->cgb.dmaActive = p[4]; b->cgb.dmaMode = p[5]; b->cgb.dmaSize = p[6];
    b->cgb.dmaSource = (uint16_t)g16(p + 7); b->cgb.dmaDest = (uint16_t)g16(p + 9); p += 11;
    memcpy(b->wram, p, WRAM_SIZE); p += WRAM_SIZE; memcpy(b->vram, p, VRAM_SIZE); p += VRAM_SIZE;
    memcpy(b->oam, p, OAM_SIZE); p += OAM_SIZE;       memcpy(b->hram_io, p, HRAM_IO_SIZE); p += HRAM_IO_SIZE;
    apu_load(&g->apu, p); p += APU_ST;
    if (g->ram_size) memcpy(g->cram, p, g->ram_size);
    g->a_pos = g->a_cnt = 0;
    g->dead = 0;
    return 0;
}

static void api_unload(void) {
    if (!g) return;
    g->loaded = 0; g->dead = 0; g->rom = NULL; g->rom_size = 0; g->ram_size = 0; g->a_pos = g->a_cnt = 0;
}

static const jx_core_api s_api = {
    JX_CORE_API_VERSION, api_info, api_init, api_load, api_reset, api_run_frame, api_video, api_audio,
    api_state_size, api_state_save, api_state_load, api_unload
};

const jx_core_api *jx_core_gbc_get_api(void) { return &s_api; }
#ifdef JX_CORE_BUILD_SO
const jx_core_api *jx_core_get_api(void) { return &s_api; }
#endif

/* ---------- дополнения ---------- */
int jx_core_gb_sram(uint8_t **p, size_t *n) {
    if (!g || !g->loaded || !p || !n) return -1;
    *p = g->cram; *n = g->ram_size;
    return 0;
}
int jx_core_gb_load_sram(const uint8_t *buf, size_t n) {
    if (!g || !g->loaded || (!buf && n)) return -1;
    if (n > g->ram_size) return -1;
    if (n) memcpy(g->cram, buf, n);
    if (n < g->ram_size) memset(g->cram + n, 0, g->ram_size - n);
    return 0;
}
/* Палитра DMG-игр: 4 оттенка на все три плоскости (BG/OBJ0/OBJ1). NULL = авто-палитра по названию игры. */
void jx_core_gb_set_palette(const uint16_t pal[4]) {
    int p, i;
    if (!pal) { if (g) { /* вернуть авто-палитру */ uint8_t id = (uint8_t)(gb_colour_hash(&g->gb) & 7u); memcpy(s_pal, s_palettes[id], sizeof s_pal); build_lut(g); } return; }
    for (p = 0; p < 3; p++) for (i = 0; i < 4; i++) s_pal[p * 4 + i] = pal[i];
    if (g) build_lut(g);
}
void jx_core_gb_set_serial(void (*tx)(uint8_t byte)) { s_serial = tx; }

/* Контракт Actions: _init — точка входа ELF, dlsym читает .dlsym/.dlstr. */
#ifdef JX_CORE_BUILD_SO
__attribute__((section(".init"), used)) void _init(void) { }
__attribute__((section(".fini"), used)) void _fini(void) { }
DL_EXPORT_SYMBOL(jx_core_get_api)
DL_EXPORT_SYMBOL(jx_core_gb_sram)
DL_EXPORT_SYMBOL(jx_core_gb_load_sram)
#endif
