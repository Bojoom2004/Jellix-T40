/* Ядро Mega Drive / Master System / Game Gear на PicoDrive (MAME-лицензия, без коммерческого использования), ABI jx_core v1.
 * Собственный минимальный фронтенд вместо platform/libretro (без CD/32X/mp3/файлов). Настройки — jx_opts.h.
 * НЕ ПРОВЕРЕНО на консоли. */
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include "jx_core.h"
#include "jx.h"
#include "jx_log.h"
#include "jx_opts.h"
#include "jx_libc.h"
#include <pico/pico_int.h>
#include <pico/state.h>
#include <pico/sound/mix.h>
#include <platform/common/input_pico.h>

#define VW 320
#define VH 240
#define SND_MAX_PAIRS 1100                  /* 44100/50 = 882 пар + запас */
#define RING 4096

int jx_skip_next = 0;   /* v1.40: ручной пропуск кадра от эмулятора */
void jx_core_skip_next(int v) { jx_skip_next = v; }
static jx_core_info s_info = { "Mega Drive / Master System / Game Gear", "md|gen|smd|bin|sms|gg|sg|68k", 320, 240, 60, 22050, 8u * 1024u * 1024u };
static const jx_core_env *genv;
static int loaded;
static uint16_t *vbuf; static int v_w = 320, v_h = 224, v_off;
static int16_t sndbuf[SND_MAX_PAIRS * 2 + 64];
static int16_t ring[RING * 2]; static unsigned r_r, r_w, r_n;
static unsigned fcount; static size_t state_sz;

/* --- настройки --- */
static const char *o_region = "auto", *o_pad = "6button", *o_fs = "0", *o_fm = "on", *o_psg = "on", *o_rate = "22050", *o_oc = "0";
static jx_option opts[] = {
    { "region", "Регион", "auto|us|eu|jp", "auto" },
    { "pad", "Геймпад", "6button|3button", "6button" },
    { "frameskip", "Пропуск кадров", "0|1|2", "0" },
    { "fm", "Звук FM (YM2612)", "on|off", "on" },
    { "psg", "Звук PSG", "on|off", "on" },
    { "sound_rate", "Частота звука (Гц), со следующего запуска", "22050|32000|44100", "22050" },
    { "overclock_68k", "Разгон 68k, %", "0|25|50|75|100", "0" },
};
#define NOPT ((int)(sizeof(opts) / sizeof(opts[0])))
static int streq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static int num(const char *s) { int v = 0; while (*s >= '0' && *s <= '9') v = v * 10 + *s++ - '0'; return v; }
static void apply_opts(void) {
    o_region = opts[0].current; o_pad = opts[1].current; o_fs = opts[2].current; o_fm = opts[3].current; o_psg = opts[4].current; o_rate = opts[5].current; o_oc = opts[6].current;
    PicoIn.regionOverride = streq(o_region, "us") ? 4 : streq(o_region, "eu") ? 8 : streq(o_region, "jp") ? 1 : 0;
    if (streq(o_fm, "on")) PicoIn.opt |= POPT_EN_FM; else PicoIn.opt &= ~POPT_EN_FM;
    if (streq(o_psg, "on")) PicoIn.opt |= POPT_EN_PSG; else PicoIn.opt &= ~POPT_EN_PSG;
    PicoIn.overclockM68k = (unsigned short)num(o_oc);
    s_info.audio_rate = (uint32_t)num(o_rate);
}
int jx_core_option_count(void) { return NOPT; }
const jx_option *jx_core_option_get(int i) { return (i >= 0 && i < NOPT) ? &opts[i] : 0; }
int jx_core_option_set(const char *key, const char *value) {
    int i;
    for (i = 0; i < NOPT; i++) if (streq(opts[i].key, key)) {
        const char *p = opts[i].values;
        while (*p) {
            const char *q = p; const char *v = value;
            while (*q && *q != '|' && *q == *v) { q++; v++; }
            if ((*q == 0 || *q == '|') && *v == 0) {
                /* current должен указывать на строку с нулём в конце: берём литерал из таблицы значений нельзя, поэтому ищем среди известных */
                static const char *const known[] = { "auto","us","eu","jp","6button","3button","0","1","2","on","off","22050","32000","44100","25","50","75","100" };
                unsigned k; for (k = 0; k < sizeof(known) / sizeof(known[0]); k++) if (streq(known[k], value)) { opts[i].current = known[k]; if (loaded || i != 5) apply_opts(); return 0; }
                return -1;
            }
            while (*p && *p != '|') p++; if (*p == '|') p++;
        }
        return -1;
    }
    return -1;
}
size_t jx_core_sram_size(void) { return (loaded && Pico.sv.data && Pico.sv.size && (Pico.sv.flags & SRF_ENABLED)) ? (size_t)Pico.sv.size : 0; }
void *jx_core_sram_data(void) { return (loaded && Pico.sv.size && (Pico.sv.flags & SRF_ENABLED)) ? Pico.sv.data : 0; }

/* --- сервисы платформы, которых требует PicoDrive --- */
void lprintf(const char *fmt, ...) { (void)fmt; }
void emu_video_mode_change(int start_line, int line_count, int start_col, int col_count) {
    (void)start_col;
    v_w = col_count; v_h = line_count > VH ? VH : line_count;
    if (vbuf) { size_t i; for (i = 0; i < (size_t)VW * VH; i++) vbuf[i] = 0; PicoDrawSetOutBuf(vbuf, v_w * 2); }
    v_off = v_w * start_line;
    if (v_off > v_w * (VH - 1)) v_off = v_w * (VH - 1);
    Pico.m.dirtyPal = 1;
}
void emu_32x_startup(void) {}
void cache_flush_d_inval_i(void *a, void *b) { (void)a; (void)b; }
void *plat_mmap(unsigned long addr, size_t size, int need_exec, int is_fixed) { (void)addr; (void)need_exec; (void)is_fixed; return calloc(1, size); }
void *plat_mremap(void *ptr, size_t o, size_t n) { void *p = realloc(ptr, n); (void)o; return p; }
void plat_munmap(void *ptr, size_t size) { (void)size; free(ptr); }
void *plat_mem_get_for_drc(size_t size) { (void)size; return 0; }
int plat_mem_set_exec(void *ptr, size_t size) { (void)ptr; (void)size; return -1; }
int plat_drc_jit_set_exec(void *ptr, size_t size) { (void)ptr; (void)size; return -1; }
void plat_drc_jit_protect(int w) { (void)w; }
int mp3_get_bitrate(void *f, int size) { (void)f; (void)size; return 0; }
void mp3_start_play(void *f, int pos) { (void)f; (void)pos; }
void mp3_update(int *b, int l, int s) { (void)b; (void)l; (void)s; }
int ogg_get_length(void *f) { (void)f; return 0; }
void ogg_start_play(void *f, int o) { (void)f; (void)o; }
void ogg_stop_play(void) {}
void ogg_update(int *b, int l, int s) { (void)b; (void)l; (void)s; }

static void snd_write(int len) {
    const int16_t *s = (const int16_t *)PicoIn.sndOut; int n = len / 4, i;
    for (i = 0; i < n && r_n < RING; i++) { ring[r_w * 2] = s[2 * i]; ring[r_w * 2 + 1] = s[2 * i + 1]; r_w = (r_w + 1) % RING; r_n++; }
}

/* --- jx_core_api --- */
static const jx_core_info *api_info(void) { return &s_info; }
static int api_init(const jx_core_env *env, void *mem, size_t size) {
    unsigned i;
    if (!mem || size < 2u * 1024u * 1024u) return -1;
    genv = env; jx_libc_init(mem, size);
    vbuf = (uint16_t *)calloc(2, (size_t)VW * VH);
    if (!vbuf) return -1;
    PicoIn.opt = POPT_EN_STEREO | POPT_EN_FM | POPT_EN_PSG | POPT_EN_Z80 | POPT_ACC_SPRITES | POPT_DIS_32C_BORDER | POPT_EN_GG_LCD;
    PicoIn.sndRate = 22050; PicoIn.autoRgnOrder = 0x184;
    PicoInit();
    for (i = 0; i < (unsigned)NOPT; i++) ;
    apply_opts();
    loaded = 0; r_r = r_w = r_n = 0; fcount = 0; state_sz = 0;
    return 0;
}
static int api_load(const uint8_t *rom, size_t size, const char *path) {
    enum media_type_e mt;
    if (!rom || size < 0x200) return -1;
    mt = PicoLoadMedia(path ? path : "game.md", rom, (unsigned)size, 0, 0, 0, 0);
    if (mt != PM_MD_CART && mt != PM_MARK3) { if (genv && genv->log) genv->log(JX_LOG_ERROR, "MD: unsupported or bad ROM"); return -1; }
    PicoIn.sndOut = sndbuf; PicoIn.writeSound = snd_write;
    PicoIn.sndRate = num(o_rate); s_info.audio_rate = (uint32_t)PicoIn.sndRate;
    apply_opts();
    PicoLoopPrepare();
    PsndRerate(0);
    PicoIn.opt |= POPT_DIS_32C_BORDER; PicoIn.opt &= ~(POPT_ALT_RENDERER | POPT_EN_SOFTSCALE);
    PicoDrawSetOutFormat(PDF_RGB555, 0);
    PicoDrawSetOutBuf(vbuf, 320 * 2);
    PicoReset();
    s_info.fps = (uint16_t)(Pico.m.pal ? 50 : 60);
    loaded = 1; state_sz = 0; fcount = 0; r_r = r_w = r_n = 0;
    return 0;
}
static void api_reset(void) { if (loaded) PicoReset(); }
static void api_run_frame(uint16_t b) {
    unsigned short p = 0; int fs;
    if (!loaded) return;
    if (b & JX_BIT(JX_UP)) p |= 1 << GBTN_UP;       if (b & JX_BIT(JX_DOWN)) p |= 1 << GBTN_DOWN;
    if (b & JX_BIT(JX_LEFT)) p |= 1 << GBTN_LEFT;   if (b & JX_BIT(JX_RIGHT)) p |= 1 << GBTN_RIGHT;
    if (b & JX_BIT(JX_B)) p |= 1 << GBTN_B;         if (b & JX_BIT(JX_A)) p |= 1 << GBTN_C;
    if (b & JX_BIT(JX_Y)) p |= 1 << GBTN_A;         if (b & JX_BIT(JX_START)) p |= 1 << GBTN_START;
    if (streq(o_pad, "6button")) {
        if (b & JX_BIT(JX_X)) p |= 1 << GBTN_Y;      if (b & JX_BIT(JX_L1)) p |= 1 << GBTN_X;
        if (b & JX_BIT(JX_R1)) p |= 1 << GBTN_Z;     if (b & JX_BIT(JX_SELECT)) p |= 1 << GBTN_MODE;
    }
    PicoIn.pad[0] = p; PicoIn.pad[1] = PicoIn.pad[2] = PicoIn.pad[3] = 0;
    fs = num(o_fs);
    PicoIn.skipFrame = (fs && (fcount % (unsigned)(fs + 1)) != 0) ? 1 : 0;
    if (jx_skip_next) PicoIn.skipFrame = 1;
    fcount++;
    PicoFrame();
}
static const uint16_t *api_video(int *w, int *h, int *stride) {
    if (!loaded) return 0;
    if (w) *w = v_w; if (h) *h = v_h; if (stride) *stride = v_w;
    return vbuf + v_off;
}
static size_t api_audio(int16_t *out, size_t max) {
    size_t n = 0;
    if (!out) return 0;
    while (n < max && r_n) { out[2 * n] = ring[r_r * 2]; out[2 * n + 1] = ring[r_r * 2 + 1]; r_r = (r_r + 1) % RING; r_n--; n++; }
    return n;
}
/* состояние через PicoStateFP в память */
struct mstate { const char *rb; char *wb; size_t size, pos; };
static size_t st_read(void *p, size_t sz, size_t nm, void *f) { struct mstate *s = (struct mstate *)f; size_t n = sz * nm, i; if (s->pos + n > s->size) { if (s->pos >= s->size) return 0; n = s->size - s->pos; } for (i = 0; i < n; i++) ((char *)p)[i] = s->rb[s->pos + i]; s->pos += n; return n; }
static size_t st_write(void *p, size_t sz, size_t nm, void *f) { struct mstate *s = (struct mstate *)f; size_t n = sz * nm, i; if (s->pos + n > s->size) { if (s->pos >= s->size) return 0; n = s->size - s->pos; } for (i = 0; i < n; i++) s->wb[s->pos + i] = ((char *)p)[i]; s->pos += n; return n; }
static size_t st_skip(void *p, size_t sz, size_t nm, void *f) { struct mstate *s = (struct mstate *)f; (void)p; s->pos += sz * nm; return sz * nm; }
static size_t st_eof(void *f) { struct mstate *s = (struct mstate *)f; return s->pos >= s->size; }
static int st_seek(void *f, long off, int wh) { struct mstate *s = (struct mstate *)f; if (wh == 0) s->pos = (size_t)off; else if (wh == 1) s->pos += off; else s->pos = (size_t)((long)s->size + off); return (int)s->pos; }
/* Состояние = u32 CRC32 + u32 размер + blob PicoDrive. Битое состояние отклоняется. */
static uint32_t crc32_buf(const uint8_t *p, size_t n) {
    uint32_t c = 0xFFFFFFFFu; int k;
    while (n--) { c ^= *p++; for (k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u))); }
    return ~c;
}
static void put32(uint8_t *b, uint32_t n) { b[0] = (uint8_t)n; b[1] = (uint8_t)(n >> 8); b[2] = (uint8_t)(n >> 16); b[3] = (uint8_t)(n >> 24); }
static uint32_t get32(const uint8_t *b) { return b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24); }
static size_t api_state_size(void) {
    struct mstate s; int r;
    if (!loaded) return 0;
    if (state_sz) return state_sz;
    s.rb = 0; s.wb = 0; s.size = 0; s.pos = 0;
    r = PicoStateFP(&s, 1, 0, st_skip, 0, st_seek);
    state_sz = r ? 0 : s.pos + 8; return state_sz;
}
static int api_state_save(uint8_t *buf, size_t cap) {
    struct mstate s; size_t n = api_state_size(), i;
    if (!n || cap < n) return -1;
    for (i = 8; i < n; i++) buf[i] = 0;
    s.rb = 0; s.wb = (char *)buf + 8; s.size = n - 8; s.pos = 0;
    if (PicoStateFP(&s, 1, 0, st_write, 0, st_seek) != 0) return -1;
    put32(buf, crc32_buf(buf + 8, n - 8)); put32(buf + 4, (uint32_t)(n - 8));
    return 0;
}
static int api_state_load(const uint8_t *buf, size_t size) {
    struct mstate s; size_t n = api_state_size();
    if (!n || size != n || get32(buf + 4) != (uint32_t)(n - 8) || get32(buf) != crc32_buf(buf + 8, n - 8)) return -1;
    s.rb = (const char *)buf + 8; s.wb = 0; s.size = n - 8; s.pos = 0;
    r_r = r_w = r_n = 0;
    return PicoStateFP(&s, 0, st_read, 0, st_eof, st_seek) == 0 ? 0 : -1;
}
static void api_unload(void) { if (loaded) { PicoCartUnload(); loaded = 0; } }
static const jx_core_api s_api = { JX_CORE_API_VERSION, api_info, api_init, api_load, api_reset, api_run_frame, api_video, api_audio, api_state_size, api_state_save, api_state_load, api_unload };
const jx_core_api *jx_core_get_api(void) { return &s_api; }
