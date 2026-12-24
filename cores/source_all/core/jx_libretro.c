/* Универсальный адаптер libretro -> jx_core_api (ABI v1) + расширения настроек/SRAM.
 * Параметры ядра задаются при сборке: JXLR_NAME, JXLR_EXT, JXLR_W, JXLR_H, JXLR_FPS, JXLR_RATE, JXLR_MEM.
 * Память: арена хоста (malloc из jx_libc.c). Без float, без libc. НЕ проверено на консоли. */
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdarg.h>
#include "jx_core.h"
#include "jx.h"
#include "jx_opts.h"
#include "jx_libc.h"
#include "jx_log.h"
#include <stdlib.h>
#include "libretro.h"

#ifndef JXLR_NAME
# define JXLR_NAME "Libretro core"
#endif
#ifndef JXLR_EXT
# define JXLR_EXT "rom"
#endif
#ifndef JXLR_W
# define JXLR_W 256
#endif
#ifndef JXLR_H
# define JXLR_H 240
#endif
#ifndef JXLR_FPS
# define JXLR_FPS 60
#endif
#ifndef JXLR_RATE
# define JXLR_RATE 32000
#endif
#ifndef JXLR_MEM
# define JXLR_MEM (512u * 1024u)
#endif

#ifndef JXLR_FRAME_PAIRS
# define JXLR_FRAME_PAIRS 4096          /* кольцо звука, пар */
#endif
#define MAXOPT 80
#define POOL 12288

extern void retro_set_environment(retro_environment_t); extern void retro_set_video_refresh(retro_video_refresh_t);
extern void retro_set_audio_sample(retro_audio_sample_t); extern void retro_set_audio_sample_batch(retro_audio_sample_batch_t);
extern void retro_set_input_poll(retro_input_poll_t); extern void retro_set_input_state(retro_input_state_t);
extern void retro_init(void); extern void retro_deinit(void);
extern bool retro_load_game(const struct retro_game_info *); extern void retro_unload_game(void);
extern void retro_get_system_av_info(struct retro_system_av_info *); extern void retro_reset(void); extern void retro_run(void);
extern size_t retro_serialize_size(void); extern bool retro_serialize(void *, size_t); extern bool retro_unserialize(const void *, size_t);
extern void *retro_get_memory_data(unsigned); extern size_t retro_get_memory_size(unsigned);

static const jx_core_info s_info = { JXLR_NAME, JXLR_EXT, JXLR_W, JXLR_H, JXLR_FPS, JXLR_RATE, JXLR_MEM };
static const jx_core_env *genv;
static int inited, loaded;
static uint16_t keys;
static unsigned pixfmt = RETRO_PIXEL_FORMAT_0RGB1555;
static const void *vdata; static unsigned vw, vh; static size_t vpitch;
static uint16_t *vconv; static size_t vconv_cap;
static int16_t aring[JXLR_FRAME_PAIRS * 2]; static unsigned a_r, a_w, a_n;
static unsigned core_rate;
static size_t state_sz;
static char sysdir[] = "/mnt/card/jellix";

/* ---------- настройки ---------- */
static jx_option opts[MAXOPT]; static int nopt;
static char pool[POOL]; static unsigned pool_n;
static unsigned opt_dirty;
static const char *pool_add(const char *s) {
    unsigned n = 0; char *d = pool + pool_n;
    while (s[n]) n++;
    if (pool_n + n + 1 > POOL) return "";
    { unsigned i; for (i = 0; i <= n; i++) d[i] = s[i]; }
    pool_n += n + 1; return d;
}
static int streq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static jx_option *opt_find(const char *key) { int i; for (i = 0; i < nopt; i++) if (streq(opts[i].key, key)) return &opts[i]; return 0; }
static void opt_add(const char *key, const char *desc, const char *const *vals, int nv, const char *def) {
    char buf[512]; unsigned n = 0; int i; jx_option *o;
    if (nopt >= MAXOPT || !key) return;
    for (i = 0; i < nv; i++) {
        const char *v = vals[i]; if (i) buf[n++] = '|';
        while (*v && n < sizeof(buf) - 2) buf[n++] = *v++;
    }
    buf[n] = 0;
    o = &opts[nopt++]; o->key = pool_add(key); o->desc = pool_add(desc ? desc : key); o->values = pool_add(buf);
    o->current = def ? pool_add(def) : (nv ? pool_add(vals[0]) : "");
}
static void opt_defs_v2(const struct retro_core_option_v2_definition *d) {
    for (; d && d->key; d++) {
        const char *vals[24]; int nv = 0;
        while (nv < 24 && d->values[nv].value) { vals[nv] = d->values[nv].value; nv++; }
        opt_add(d->key, d->desc, vals, nv, d->default_value);
    }
}
static void opt_defs_v1(const struct retro_core_option_definition *d) {
    for (; d && d->key; d++) {
        const char *vals[24]; int nv = 0;
        while (nv < 24 && d->values[nv].value) { vals[nv] = d->values[nv].value; nv++; }
        opt_add(d->key, d->desc, vals, nv, d->default_value);
    }
}
static void opt_vars(const struct retro_variable *v) {      /* "Описание; a|b|c" */
    for (; v && v->key; v++) {
        const char *s = v->value; const char *vals[24]; char vb[400]; int nv = 0; unsigned n = 0;
        char desc[80]; unsigned dn = 0;
        if (!s) continue;
        while (*s && *s != ';' && dn < 79) desc[dn++] = *s++;
        desc[dn] = 0; if (*s == ';') s++; while (*s == ' ') s++;
        while (*s && n < sizeof(vb) - 2 && nv < 24) {
            vals[nv++] = vb + n;
            while (*s && *s != '|' && n < sizeof(vb) - 2) vb[n++] = *s++;
            vb[n++] = 0; if (*s == '|') s++;
        }
        { /* значения скопировать в пул до выхода из функции */
            const char *cp[24]; int i; for (i = 0; i < nv; i++) cp[i] = pool_add(vals[i]);
            opt_add(v->key, desc, cp, nv, 0);
        }
    }
}
int jx_core_option_count(void) { return nopt; }
const jx_option *jx_core_option_get(int i) { return (i >= 0 && i < nopt) ? &opts[i] : 0; }
int jx_core_option_set(const char *key, const char *value) {
    jx_option *o = opt_find(key); const char *p; unsigned kl;
    if (!o || !value) return -1;
    kl = 0; while (value[kl]) kl++;
    for (p = o->values; *p;) {          /* значение должно входить в список */
        unsigned n = 0; while (p[n] && p[n] != '|') n++;
        if (n == kl) { unsigned i; for (i = 0; i < n && p[i] == value[i]; i++) ; if (i == n) { char *d = (char *)o->current; (void)d; o->current = pool_add(value); opt_dirty = 1; return 0; } }
        p += n; if (*p == '|') p++;
    }
    return -1;
}
size_t jx_core_sram_size(void) { return loaded ? retro_get_memory_size(RETRO_MEMORY_SAVE_RAM) : 0; }
void *jx_core_sram_data(void) { return loaded ? retro_get_memory_data(RETRO_MEMORY_SAVE_RAM) : 0; }

/* ---------- libretro callbacks ---------- */
static void lr_log(enum retro_log_level lv, const char *fmt, ...) {
    char b[96]; va_list ap; extern int vsnprintf(char *, size_t, const char *, va_list);
    va_start(ap, fmt); vsnprintf(b, sizeof(b), fmt, ap); va_end(ap);
    if (genv && genv->log) genv->log(lv >= RETRO_LOG_ERROR ? JX_LOG_ERROR : (lv == RETRO_LOG_WARN ? JX_LOG_WARN : JX_LOG_DEBUG), b);
}
static bool lr_env(unsigned cmd, void *data) {
    switch (cmd & 0xFFFF) {
    case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool *)data = true; return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: pixfmt = *(const unsigned *)data; return pixfmt <= RETRO_PIXEL_FORMAT_RGB565;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: case RETRO_ENVIRONMENT_GET_CORE_ASSETS_DIRECTORY:
        *(const char **)data = sysdir; return true;
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: ((struct retro_log_callback *)data)->log = lr_log; return true;
    case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION: *(unsigned *)data = 2; return true;
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2: opt_defs_v2(((const struct retro_core_options_v2 *)data)->definitions); return true;
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL: { const struct retro_core_options_v2_intl *i = (const struct retro_core_options_v2_intl *)data; if (i->us) opt_defs_v2(i->us->definitions); return true; }
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS: opt_defs_v1((const struct retro_core_option_definition *)data); return true;
    case RETRO_ENVIRONMENT_SET_VARIABLES: opt_vars((const struct retro_variable *)data); return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        struct retro_variable *v = (struct retro_variable *)data; jx_option *o = v->key ? opt_find(v->key) : 0;
        if (!o) { v->value = 0; return false; } v->value = o->current; return true; }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *(bool *)data = opt_dirty ? true : false; opt_dirty = 0; return true;
    case RETRO_ENVIRONMENT_GET_OVERSCAN: *(bool *)data = false; return true;
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS: return false;
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS: case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO: case RETRO_ENVIRONMENT_SET_GEOMETRY:
    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: case RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL: case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME:
    case RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS: case RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS: case RETRO_ENVIRONMENT_SET_MEMORY_MAPS:
    case RETRO_ENVIRONMENT_SET_CONTENT_INFO_OVERRIDE: case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY: case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_UPDATE_DISPLAY_CALLBACK:
    case RETRO_ENVIRONMENT_SET_MINIMUM_AUDIO_LATENCY: case RETRO_ENVIRONMENT_SET_ROTATION: case RETRO_ENVIRONMENT_SET_VARIABLE:
        return true;
    default: return false;
    }
}
static int vnew = 1;   /* 1 — после последнего опроса ядро выдало НОВЫЙ кадр (при пропуске кадров video_cb(NULL)) */
static void lr_video(const void *d, unsigned w, unsigned h, size_t pitch) { if (d) { vdata = d; vw = w; vh = h; vpitch = pitch; vnew = 1; } }
int jx_core_frame_new(void) { int r = vnew; vnew = 0; return r; }
static void lr_a1(int16_t l, int16_t r) { if (a_n < JXLR_FRAME_PAIRS) { aring[a_w * 2] = l; aring[a_w * 2 + 1] = r; a_w = (a_w + 1) % JXLR_FRAME_PAIRS; a_n++; } }
static size_t lr_ab(const int16_t *d, size_t n) { size_t i; for (i = 0; i < n; i++) lr_a1(d[2 * i], d[2 * i + 1]); return n; }
static void lr_poll(void) {}
#ifdef JX_TRACE
extern unsigned jx_tk_n, jx_tk[8192];
#endif
static int16_t lr_input(unsigned port, unsigned dev, unsigned idx, unsigned id) {
    uint16_t k = keys; (void)idx;
#ifdef JX_TRACE
    if (jx_tk_n < 8192) jx_tk[jx_tk_n++] = (port << 24) | ((dev & 0xFF) << 16) | (id << 8) | (k & 0xFF) | ((k >> 2) & 0x100);
#endif
    if (port || (dev & 0xFF) != RETRO_DEVICE_JOYPAD) return 0;
    switch (id) {
    case RETRO_DEVICE_ID_JOYPAD_UP: return !!(k & JX_BIT(JX_UP)); case RETRO_DEVICE_ID_JOYPAD_DOWN: return !!(k & JX_BIT(JX_DOWN));
    case RETRO_DEVICE_ID_JOYPAD_LEFT: return !!(k & JX_BIT(JX_LEFT)); case RETRO_DEVICE_ID_JOYPAD_RIGHT: return !!(k & JX_BIT(JX_RIGHT));
    case RETRO_DEVICE_ID_JOYPAD_A: return !!(k & JX_BIT(JX_A)); case RETRO_DEVICE_ID_JOYPAD_B: return !!(k & JX_BIT(JX_B));
    case RETRO_DEVICE_ID_JOYPAD_X: return !!(k & JX_BIT(JX_X)); case RETRO_DEVICE_ID_JOYPAD_Y: return !!(k & JX_BIT(JX_Y));
    case RETRO_DEVICE_ID_JOYPAD_L: return !!(k & JX_BIT(JX_L1)); case RETRO_DEVICE_ID_JOYPAD_R: return !!(k & JX_BIT(JX_R1));
    case RETRO_DEVICE_ID_JOYPAD_L2: return !!(k & JX_BIT(JX_L2)); case RETRO_DEVICE_ID_JOYPAD_R2: return !!(k & JX_BIT(JX_R2));
    case RETRO_DEVICE_ID_JOYPAD_START: return !!(k & JX_BIT(JX_START)); case RETRO_DEVICE_ID_JOYPAD_SELECT: return !!(k & JX_BIT(JX_SELECT));
    default: return 0;
    }
}

/* ---------- jx_core_api ---------- */
static const jx_core_info *api_info(void) { return &s_info; }
static int api_init(const jx_core_env *env, void *mem, size_t size) {
    if (!mem || size < 512u * 1024u) return -1;
    genv = env; jx_libc_init(mem, size);
    nopt = 0; pool_n = 0; opt_dirty = 0; loaded = 0; a_r = a_w = a_n = 0; vdata = 0; keys = 0;
    retro_set_environment(lr_env); retro_set_video_refresh(lr_video);
    retro_set_audio_sample(lr_a1); retro_set_audio_sample_batch(lr_ab);
    retro_set_input_poll(lr_poll); retro_set_input_state(lr_input);
    retro_init(); inited = 1; return 0;
}
static int api_load(const uint8_t *rom, size_t size, const char *path) {
    struct retro_game_info gi; struct retro_system_av_info av;
    if (!inited || !rom) return -1;
    gi.path = path; gi.data = rom; gi.size = size; gi.meta = 0;
    if (!retro_load_game(&gi)) { if (genv && genv->log) genv->log(JX_LOG_ERROR, "libretro: retro_load_game failed"); return -1; }
    retro_get_system_av_info(&av);
    core_rate = (unsigned)(av.timing.sample_rate + 0.5);
    if (core_rate != s_info.audio_rate && genv && genv->log) genv->log(JX_LOG_WARN, "libretro: audio rate differs from info()");
    loaded = 1; state_sz = 0; vdata = 0;
    return 0;
}
static void api_reset(void) { if (loaded) retro_reset(); }
static void api_run_frame(uint16_t b) { if (!loaded) return; keys = b; retro_run(); }
static const uint16_t *api_video(int *w, int *h, int *stride) {
    if (!loaded || !vdata) return 0;
    if (pixfmt == RETRO_PIXEL_FORMAT_RGB565) { if (w) *w = (int)vw; if (h) *h = (int)vh; if (stride) *stride = (int)(vpitch / 2); return (const uint16_t *)vdata; }
    {   /* конвертация в RGB565 */
        size_t need = (size_t)vw * vh * 2; unsigned x, y;
        if (need > vconv_cap) { free(vconv); vconv = (uint16_t *)malloc(need); vconv_cap = vconv ? need : 0; if (!vconv) return 0; }
        for (y = 0; y < vh; y++) {
            uint16_t *d = vconv + (size_t)y * vw;
            if (pixfmt == RETRO_PIXEL_FORMAT_0RGB1555) { const uint16_t *s = (const uint16_t *)((const uint8_t *)vdata + y * vpitch); for (x = 0; x < vw; x++) { uint16_t p = s[x]; d[x] = (uint16_t)(((p & 0x7FE0) << 1) | (p & 0x1F)); } }
            else { const uint32_t *s = (const uint32_t *)((const uint8_t *)vdata + y * vpitch); for (x = 0; x < vw; x++) { uint32_t p = s[x]; d[x] = (uint16_t)(((p >> 8) & 0xF800) | ((p >> 5) & 0x7E0) | ((p >> 3) & 0x1F)); } }
        }
        if (w) *w = (int)vw; if (h) *h = (int)vh; if (stride) *stride = (int)vw; return vconv;
    }
}
static size_t api_audio(int16_t *out, size_t max) {
    size_t n = 0;
    if (!out) return 0;
    while (n < max && a_n) { out[2 * n] = aring[a_r * 2]; out[2 * n + 1] = aring[a_r * 2 + 1]; a_r = (a_r + 1) % JXLR_FRAME_PAIRS; a_n--; n++; }
    return n;
}
/* Состояние = u32 CRC32 + u32 размер + blob ядра. Битое состояние отклоняется. */
static uint32_t crc32_buf(const uint8_t *p, size_t n) {
    uint32_t c = 0xFFFFFFFFu; int k;
    while (n--) { c ^= *p++; for (k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u))); }
    return ~c;
}
static void put32(uint8_t *b, uint32_t n) { b[0] = (uint8_t)n; b[1] = (uint8_t)(n >> 8); b[2] = (uint8_t)(n >> 16); b[3] = (uint8_t)(n >> 24); }
static uint32_t get32(const uint8_t *b) { return b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24); }
static size_t api_state_size(void) { if (!loaded) return 0; if (!state_sz) { size_t n = retro_serialize_size(); state_sz = n ? n + 8 : 0; } return state_sz; }
static int api_state_save(uint8_t *buf, size_t cap) {
    size_t n = api_state_size(); size_t i;
    if (!n || cap < n) return -1;
    for (i = 8; i < n; i++) buf[i] = 0;
    if (!retro_serialize(buf + 8, n - 8)) return -1;
    put32(buf, crc32_buf(buf + 8, n - 8)); put32(buf + 4, (uint32_t)(n - 8)); return 0;
}
static int api_state_load(const uint8_t *buf, size_t size) {
    size_t n = api_state_size();
    if (!n || size != n || get32(buf + 4) != (uint32_t)(n - 8) || get32(buf) != crc32_buf(buf + 8, n - 8)) return -1;
    a_r = a_w = a_n = 0;
    return retro_unserialize(buf + 8, n - 8) ? 0 : -1;
}
static void api_unload(void) { if (loaded) { retro_unload_game(); loaded = 0; } vdata = 0; }

static const jx_core_api s_api = { JX_CORE_API_VERSION, api_info, api_init, api_load, api_reset, api_run_frame, api_video, api_audio, api_state_size, api_state_save, api_state_load, api_unload };
const jx_core_api *jx_core_get_api(void) { return &s_api; }
size_t jx_libretro_heap_peak(void) { return jx_libc_peak(); }
