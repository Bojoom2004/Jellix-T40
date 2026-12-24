/* Ядро Game Boy для Jellix. CGB-compatible ROMs use deterministic 12-colour DMG palette mode; CGB-only CPU/VRAM features remain unsupported. Peanut-GB (MIT) is unmodified. */
#include "jx_core_gb.h"
#include "jx_log.h"
#include "jx.h"
#include <string.h>
#include <setjmp.h>

#define ENABLE_SOUND 1          /* звук: minigb_apu, см. audio_read/audio_write ниже */
#define ENABLE_LCD 1
#define PEANUT_GB_12_COLOUR 1
#define PEANUT_GB_IS_LITTLE_ENDIAN 1
#define PGB_UNREACHABLE() do { for (;;) { } } while (0)   /* three 4-colour planes: BG, OBJ0 and OBJ1 */
#include "../third_party/minigb-apu/minigb_apu.h"
/* Peanut-GB вызывает эти две функции для регистров 0xFF10..0xFF3F; определены ниже (нужен контекст ядра). */
static uint8_t audio_read(uint16_t addr);
static void audio_write(uint16_t addr, uint8_t val);
#include "../third_party/peanut-gb/peanut_gb.h"

#define JX_RGB565(r,g,b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))
#define JX_GB_ALIGN 16u
/* Опорная величина счётчиков minigb_apu: FREQ_INC_MULT (105, значение по умолчанию в minigb_apu.c) * частота. */
#define FREQ_INC_REF_JX (AUDIO_SAMPLE_RATE * 105u)

/* Всё, что нужно ядру, лежит в одной структуре внутри области лаунчера. */
typedef struct {
    struct gb_s gb;
    jmp_buf jb;
    const uint8_t *rom;
    size_t rom_size;
    size_t ram_size;              /* размер SRAM картриджа в байтах (0, если нет) */
    uint32_t rom_id;              /* отпечаток начала ROM, чтобы не загрузить состояние чужой игры */
    const jx_core_env *env;
    uint8_t loaded, dead, in_frame;
    struct minigb_apu_ctx apu;                 /* звук (minigb_apu) */
    int16_t abuf[AUDIO_SAMPLES_TOTAL];         /* звук последнего кадра: стерео, пары int16 */
    uint16_t a_pos, a_cnt;                     /* прочитано / всего пар в abuf */
    uint16_t fb[JX_GB_W * JX_GB_H];
    uint8_t cram[JX_GB_MAX_CART_RAM];
} jx_gb;

/* Единственные глобальные данные ядра: указатель на контекст, палитра и отладочный вывод (< 100 байт). */
static jx_gb *g;
static uint16_t s_pal[12];
#define GBRGB(r, g, b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))
/* Обычный Game Boy (DMG): классический зелёный экран. Три палитры (фон, объекты 0/1) одинаковы. */
static const uint16_t s_pal_dmg[12] = {
    GBRGB(186, 216, 64), GBRGB(132, 176, 56), GBRGB(70, 110, 48), GBRGB(20, 50, 30),
    GBRGB(186, 216, 64), GBRGB(132, 176, 56), GBRGB(70, 110, 48), GBRGB(20, 50, 30),
    GBRGB(186, 216, 64), GBRGB(132, 176, 56), GBRGB(70, 110, 48), GBRGB(20, 50, 30)
};
/* Game Boy Color, игра совместима с DMG: палитра по умолчанию из загрузчика CGB (фон: белый/зелёный/синий, спрайты: белый/красный). */
static const uint16_t s_pal_cgb[12] = {
    GBRGB(255, 255, 255), GBRGB(123, 255, 49), GBRGB(0, 99, 197), GBRGB(0, 0, 0),
    GBRGB(255, 255, 255), GBRGB(255, 132, 132), GBRGB(148, 58, 58), GBRGB(0, 0, 0),
    GBRGB(255, 255, 255), GBRGB(255, 132, 132), GBRGB(148, 58, 58), GBRGB(0, 0, 0)
};
static void (*s_serial)(uint8_t);

static const jx_core_info s_info = {
    "Game Boy", "gb|gbc", JX_GB_W, JX_GB_H, 60, AUDIO_SAMPLE_RATE, sizeof(jx_gb) + JX_GB_ALIGN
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

/* ---------- обратные вызовы Peanut-GB ---------- */
static uint8_t cb_rom_read(struct gb_s *gb, const uint_fast32_t addr) {
    const jx_gb *s = (const jx_gb *)gb->direct.priv;
    return addr < s->rom_size ? s->rom[addr] : 0xFF;      /* за концом файла — как пустая шина */
}
static uint8_t cb_ram_read(struct gb_s *gb, const uint_fast32_t addr) {
    const jx_gb *s = (const jx_gb *)gb->direct.priv;
    return addr < s->ram_size ? s->cram[addr] : 0xFF;
}
static void cb_ram_write(struct gb_s *gb, const uint_fast32_t addr, const uint8_t val) {
    jx_gb *s = (jx_gb *)gb->direct.priv;
    if (addr < s->ram_size) s->cram[addr] = val;
}
static void cb_lcd_line(struct gb_s *gb, const uint8_t *px, const uint_fast8_t line) {
    jx_gb *s = (jx_gb *)gb->direct.priv;
    uint16_t *d; int i;
    if (line >= JX_GB_H) return;
    d = s->fb + (size_t)line * JX_GB_W;
    for (i = 0; i < JX_GB_W; i++) {
        unsigned shade = px[i] & 3u;
        unsigned palette = (px[i] >> 4) & 3u;
        unsigned index = (palette < 3u) ? palette * 4u + shade : shade;
        d[i] = s_pal[index];
    }
}
/* Peanut-GB считает ошибку эмуляции неисправимой и ждёт, что вызов не вернётся (иначе неопределённое
 * поведение). Поэтому выходим из run_frame через longjmp и дальше держим ядро остановленным. */
static void cb_error(struct gb_s *gb, const enum gb_error_e e, const uint16_t addr) {
    jx_gb *s = (jx_gb *)gb->direct.priv;
    s->dead = 1;
    if (e == GB_INVALID_OPCODE) lg_hex(JX_LOG_ERROR, "GB: invalid opcode at ", addr);
    else if (e == GB_INVALID_READ) lg_hex(JX_LOG_ERROR, "GB: invalid read at ", addr);
    else lg_hex(JX_LOG_ERROR, "GB: emulation error at ", addr);
    longjmp(s->jb, 1);
}
static void cb_serial_tx(struct gb_s *gb, const uint8_t tx) { (void)gb; if (s_serial) s_serial(tx); }
static enum gb_serial_rx_ret_e cb_serial_rx(struct gb_s *gb, uint8_t *rx) {
    (void)gb; (void)rx; return GB_SERIAL_RX_NO_CONNECTION;
}

/* ---------- звук: регистры 0xFF10..0xFF3F ---------- */
static uint8_t audio_read(uint16_t addr) { return g ? minigb_apu_audio_read(&g->apu, addr) : 0xFF; }
static void audio_write(uint16_t addr, uint8_t val) { if (g) minigb_apu_audio_write(&g->apu, addr, val); }

/* ---------- запуск (load и reset) ---------- */
static uint32_t rom_fingerprint(const uint8_t *rom, size_t size) {
    uint32_t h = 2166136261u; size_t i;
    for (i = 0; i < size && i < 0x8000u; i++) { h ^= rom[i]; h *= 16777619u; }   /* первые 32 КиБ + размер */
    h ^= (uint32_t)size; h *= 16777619u;
    return h;
}
static void fb_fill(jx_gb *s, uint16_t c) { size_t i; for (i = 0; i < (size_t)JX_GB_W * JX_GB_H; i++) s->fb[i] = c; }

/* Чистый запуск игры. SRAM не трогает (ей занимается вызывающий). */
static int boot(jx_gb *s) {
    enum gb_init_error_e e;
    size_t ram = 0;
    memset(&s->gb, 0, sizeof s->gb);
    minigb_apu_audio_init(&s->apu);                    /* до gb_init: gb_reset пишет в регистры звука */
    s->a_pos = 0; s->a_cnt = 0;
    e = gb_init(&s->gb, cb_rom_read, cb_ram_read, cb_ram_write, cb_error, s);
    if (e != GB_INIT_NO_ERROR) {
        lg(JX_LOG_ERROR, e == GB_INIT_CARTRIDGE_UNSUPPORTED ? "GB: unsupported cartridge type"
                                                              : "GB: bad header checksum");
        return -1;
    }
    { uint8_t cgbf = cb_rom_read(&s->gb, 0x143); memcpy(s_pal, (cgbf & 0x80u) ? s_pal_cgb : s_pal_dmg, sizeof s_pal); lg(JX_LOG_INFO, (cgbf & 0x80u) ? "GB: CGB-compatible ROM, colour palette" : "GB: DMG ROM, green palette"); }
    gb_init_lcd(&s->gb, cb_lcd_line);
    if (s_serial) gb_init_serial(&s->gb, cb_serial_tx, cb_serial_rx);
    if (gb_get_save_size_s(&s->gb, &ram) != 0 || ram > JX_GB_MAX_CART_RAM) ram = 0;
    s->ram_size = ram;
    s->dead = 0;
    fb_fill(s, s_pal[0]);
    return 0;
}

/* ---------- API ---------- */
static const jx_core_info *api_info(void) { return &s_info; }

static int api_init(const jx_core_env *env, void *mem, size_t mem_size) {
    uintptr_t a; size_t pad;
    if (!mem) return -1;
    a = (uintptr_t)mem;
    pad = (JX_GB_ALIGN - (size_t)(a & (JX_GB_ALIGN - 1u))) & (JX_GB_ALIGN - 1u);
    if (mem_size < pad + sizeof(jx_gb)) return -1;
    g = (jx_gb *)((uint8_t *)mem + pad);
    memset(g, 0, sizeof *g);
    g->env = env;
    return 0;
}

static int api_load(const uint8_t *rom, size_t size, const char *path) {
    (void)path;
    if (!g) return -1;
    g->loaded = 0; g->dead = 0; g->rom = NULL; g->rom_size = 0; g->ram_size = 0;
    if (!rom || size < 0x150u || size > JX_GB_MAX_ROM) { lg(JX_LOG_ERROR, "GB: bad ROM size"); return -1; }
    /* Peanut-GB индексирует свои таблицы байтами заголовка без проверки: 0x148 -> 9 значений,
     * 0x149 -> 6 значений. Мусорный заголовок вывел бы чтение за границы, поэтому отсекаем здесь. */
    if (rom[0x148] > 8 || rom[0x149] > 5) { lg(JX_LOG_ERROR, "GB: bad ROM/RAM size code"); return -1; }
    if (rom[0x143] == 0xC0) { lg(JX_LOG_ERROR, "GB: Game Boy Color only games are not supported"); return -1; }
    memset(g->cram, 0, sizeof g->cram);
    g->rom = rom; g->rom_size = size;
    g->rom_id = rom_fingerprint(rom, size);
    if (boot(g) != 0) { g->rom = NULL; g->rom_size = 0; return -1; }
    g->loaded = 1;
    return 0;
}

static void api_reset(void) {
    if (!g || !g->loaded) return;
    if (boot(g) != 0) g->loaded = 0;                  /* ROM не менялась, но на всякий случай */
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
    g->in_frame = 1;
    if (setjmp(g->jb) == 0) gb_run_frame(&g->gb);
    g->in_frame = 0;
    if (g->dead) return;
    minigb_apu_audio_callback(&g->apu, g->abuf);       /* звук за этот кадр (548 пар при 32768 Гц) */
    g->a_pos = 0; g->a_cnt = AUDIO_SAMPLES;
    /* Выключенный экран у настоящего Game Boy светлый; Peanut-GB в этом случае ничего не рисует. */
    if (!(g->gb.hram_io[IO_LCDC] & LCDC_ENABLE)) fb_fill(g, s_pal[0]);
}

static const uint16_t *api_video(int *w, int *h, int *stride) {
    if (!g || !g->loaded) return NULL;
    if (w) *w = JX_GB_W;
    if (h) *h = JX_GB_H;
    if (stride) *stride = JX_GB_W;
    return g->fb;
}

/* Отдаёт непрочитанные пары последнего кадра (можно забирать частями). Следующий run_frame заменяет
 * буфер: то, что не забрали, пропадает. При остановленном ядре и без игры звука нет. */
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
 * Формат (все числа little-endian, ширины фиксированы, поэтому состояние переносится между ПК и
 * устройством):  "JGB2" | u32 длина тела | u32 отпечаток ROM | u32 CRC32 тела | тело.
 * Тело: регистры CPU (12) | флаги (1) | MBC (5) | RTC (10) | счётчики 6*u32 | палитры и окно (14) |
 * WRAM 8192 | VRAM 8192 | OAM 160 | HRAM/IO 256 | звук APU 278 | SRAM картриджа (ram_size). */
#define ST_HDR 16u
#define APU_CH 57u                                   /* байт на канал */
#define APU_ST (4u * APU_CH + 2u + AUDIO_MEM_SIZE)   /* 4 канала + громкость L/R + регистры = 278 */
#define ST_FIXED (12u + 1u + 5u + 10u + 24u + 14u + WRAM_SIZE + VRAM_SIZE + OAM_SIZE + HRAM_IO_SIZE + APU_ST)

static void p16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void p32(uint8_t *p, uint32_t v) { p16(p, v); p16(p + 2, v >> 16); }
static uint32_t g16(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static uint32_t g32(const uint8_t *p) { return g16(p) | (g16(p + 2) << 16); }

static uint32_t crc32_of(const uint8_t *d, size_t n) {
    uint32_t c = 0xFFFFFFFFu; int k;
    while (n--) { c ^= *d++; for (k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u))); }
    return ~c;
}


/* Состояние звука пишется по полям (а не копией структуры): нет зависимости от выравнивания и мусора в
 * заполнителях, формат один на ПК и на устройстве. Раскладка канала (57 байт): enabled, powered, on_left,
 * on_right, volume, volume_init | freq u16, freq_counter u32, freq_inc u32, val i32 | len: load, enabled,
 * counter u32, inc u32 | env: step, up, counter u32, inc u32 | sweep: rate, shift, down, freq u16,
 * counter u32, inc u32 | 4 байта по виду канала (квадрат: duty, duty_counter; волна: sample; шум: lfsr u16,
 * wide, div). */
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

/* Допустимые значения: те, при которых minigb_apu не делит на ноль, не сдвигает на 32+ и не выходит за свои
 * таблицы. Границы счётчиков — с запасом над тем, что бывает в работе. 0 = можно загружать. */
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
    const struct gb_s *b; uint8_t *p; size_t need;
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
    memcpy(p, b->wram, WRAM_SIZE); p += WRAM_SIZE; memcpy(p, b->vram, VRAM_SIZE); p += VRAM_SIZE;
    memcpy(p, b->oam, OAM_SIZE); p += OAM_SIZE;       memcpy(p, b->hram_io, HRAM_IO_SIZE); p += HRAM_IO_SIZE;
    apu_save(&g->apu, p); p += APU_ST;
    if (g->ram_size) memcpy(p, g->cram, g->ram_size);
    buf[0] = 'J'; buf[1] = 'G'; buf[2] = 'B'; buf[3] = '2';
    p32(buf + 4, (uint32_t)(need - ST_HDR)); p32(buf + 8, g->rom_id); p32(buf + 12, crc32_of(buf + ST_HDR, need - ST_HDR));
    return 0;
}

static int api_state_load(const uint8_t *buf, size_t size) {
    struct gb_s *b; const uint8_t *p; size_t need; uint32_t v;
    if (!g || !g->loaded || !buf) return -1;
    need = api_state_size();
    if (size != need) return -1;
    if (buf[0] != 'J' || buf[1] != 'G' || buf[2] != 'B' || buf[3] != '2' || g32(buf + 4) != need - ST_HDR || g32(buf + 8) != g->rom_id) return -1;
    if (g32(buf + 12) != crc32_of(buf + ST_HDR, need - ST_HDR)) return -1;
    /* Проверка значений до применения: плохое состояние не должно ничего испортить и не должно
     * вывести эмулятор за границы своих массивов. */
    p = buf + ST_HDR;
    if (p[12] & 0xF0u) return -1;                                   /* неизвестные флаги */
    v = p[15];                                                      /* cart_ram_bank */
    if (v > 0x0Fu || (g->gb.mbc == 3 && v > 0x0Cu)) return -1;      /* индекс RTC-регистра MBC3 */
    if (g32(p + 28) >= 1024u || g32(p + 32) >= 512u || g32(p + 36) >= 0x10000u || g32(p + 40) >= 8192u ||
        g32(p + 44) > 2u * (uint32_t)((uint_fast32_t)4194304u) || g32(p + 48) >= 2u * 70224u) return -1;
    if (p[12 + 1 + 5 + 10 + 24 + 14 + WRAM_SIZE + VRAM_SIZE + OAM_SIZE + IO_LY] > 153u) return -1;  /* LY */
    if (apu_check(p + 12u + 1u + 5u + 10u + 24u + 14u + WRAM_SIZE + VRAM_SIZE + OAM_SIZE + HRAM_IO_SIZE) != 0) return -1;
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
    memcpy(b->wram, p, WRAM_SIZE); p += WRAM_SIZE; memcpy(b->vram, p, VRAM_SIZE); p += VRAM_SIZE;
    memcpy(b->oam, p, OAM_SIZE); p += OAM_SIZE;       memcpy(b->hram_io, p, HRAM_IO_SIZE); p += HRAM_IO_SIZE;
    apu_load(&g->apu, p); p += APU_ST;
    if (g->ram_size) memcpy(g->cram, p, g->ram_size);
    g->a_pos = g->a_cnt = 0;                       /* звук прежнего кадра к новому состоянию не относится */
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

const jx_core_api *jx_core_gb_get_api(void) { return &s_api; }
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
void jx_core_gb_set_palette(const uint16_t pal[4]) {
    static const uint16_t def[4] = { JX_RGB565(0xE0,0xF8,0xD0), JX_RGB565(0x88,0xC0,0x70),
                                     JX_RGB565(0x34,0x68,0x56), JX_RGB565(0x08,0x18,0x20) };
    int p, i; const uint16_t *src = pal ? pal : def;
    for (p = 0; p < 3; p++) for (i = 0; i < 4; i++) s_pal[p * 4 + i] = src[i];
}
void jx_core_gb_set_serial(void (*tx)(uint8_t byte)) { s_serial = tx; }

/* Actions plugin contract: _init is the ELF entry and dlsym reads .dlsym/.dlstr. */
#ifdef JX_CORE_BUILD_SO
#include <ucos/dlfcn.h>
__attribute__((section(".init"), used)) void _init(void) { }
__attribute__((section(".fini"), used)) void _fini(void) { }
DL_EXPORT_SYMBOL(jx_core_get_api)
DL_EXPORT_SYMBOL(jx_core_gb_sram)
DL_EXPORT_SYMBOL(jx_core_gb_load_sram)
#endif
