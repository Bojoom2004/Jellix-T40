/* jlxe_main.c — собственный emulator.app Jellix для X350/C350.
 * Запуск:  emulator.app --core /mnt/card/jellix/cores/<id>.so --rom "<путь к игре>"
 * Каждый шаг пишется в /mnt/card/jellix/emulator_log.txt (с отметкой времени, файл закрывается после каждой строки),
 * поэтому по логу видно, где именно остановился запуск.
 * Управление: кнопки из jellix/keymap.txt. RETURN — меню паузы (продолжить / сохранить / загрузить / выход).
 * START+SELECT вместе — тоже меню. PCM-путь построен по ABI штатного libgb1.so; звук на устройстве ещё НЕ ПРОВЕРЕН. */
#include "include_case.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include "act_libs.h"
#include "act_hal.h"
#include "act_font5x7.h"
#include <pthread.h>
#include "../core/jx_core.h"
#include "../core/jx_opts.h"

/* ЗАГОЛОВОК ИЗМЕНЕНИЙ v1.8 (см. docs/CHANGES_V18_RU.md):
 *  - режим 0 (по умолчанию): таймерный цикл с «опережением» на 1 кадр и ожиданием usleep внутри tick — убирает простой ~13 мс на каждый тик;
 *  - режим 1 (emu.cfg: mode=1): эмуляция и вывод кадра в отдельном потоке, GUI-поток только обрабатывает кнопки;
 *  - вывод кадра без копирования, если масштаб 1:1; быстрый путь x2; перф-лог по этапам;
 *  - большая память (SNES 20 МБ, MD 8 МБ) через sys_mem_allocate, если malloc не даёт;
 *  - настройки ядра из jellix/core_opts.cfg, SRAM обоих видов (jx_core_gb_* и jx_core_sram_*), автосохранение SRAM. */
#define JLXE_VERSION "1.40"

#define SW 480
#define SH 320
#define LOGF "/mnt/card/jellix/emulator_log.txt"

static uint16_t g_px[SW * SH];
static jx_fb g_fb = { g_px, SW, SH, SW };
static act_hal g_hal;
static int g_win = 0, g_dc = 0, g_tm = -1, g_nlog = 0;
static const jx_core_api *g_api = NULL;
static void *g_dso = NULL, *g_mem = NULL; static uint8_t *g_rom = NULL; static size_t g_rom_n = 0;
static int (*g_sram_get)(uint8_t **, size_t *) = NULL;
static int (*g_sram_put)(const uint8_t *, size_t) = NULL;
static char g_romp[300], g_name[80];
static volatile int g_run = 0, g_pause = 0, g_dirty = 1;
static int g_sel = 0, g_frames = 0;
static int g_again = 60, g_amono = 1, g_alp = 0;            /* звук: усиление %, моно, фильтр (0 выкл .. 255) */

static uint32_t g_last = 0, g_period = 16667, g_t_fps = 0;
static int g_fbhw = 0, g_hw_raw = 0;                          /* v1.27: fbhw=1 — масштаб делает железо (экономит scale+copy); 0 — программный */
static int g_fbout = 1;                                      /* v1.26, cfg fbout=1: вывод кадра через /dev/fb (DMA) вместо GUI */
static int g_opaque = 0;                                     /* v1.23, cfg opaque=N: 1 = alpha GUI-слоя 255; 2 = alpha 255 + отключить color-key; 3 = только отключить color-key (GUESS по разбору fb.ko/gui.so, на устройстве не проверено) */
static int g_barev = 1, g_hud_on = 0, g_do_bars = 0;       /* bars=N: красить поля каждые N кадров (1 = каждый кадр); fps=1: счётчик */
static char g_msg[48]; static uint32_t g_msg_until = 0;
extern int g_hal_disp_thread;
static int g_direct_on = 1;   /* emu.cfg direct=0/1 (v1.36): масштаб прямо в слот FBO */
static int g_xmap[SW], g_ymap[SH], g_geo_w = -1, g_geo_h = -1, g_geo_view = -1;
static uint16_t g_vpx[SW * SH] __attribute__((aligned(8)));   /* кадр игры после масштабирования (плотный буфер dw*dh) */
static jx_fb g_pfb;                              /* кадр ядра «как есть» (вывод без копирования) */
static jx_fb g_vfb = { g_vpx, SW, SH, SW };
static int g_dw, g_dh, g_ox, g_oy, g_view = 0, g_ovl_prev = 1, g_fullpush = 1;
static uint32_t g_pf_core, g_pf_scale, g_pf_present, g_pf_n, g_pf_pres_n;
static uint32_t g_pf_amp;   /* v1.30: пик амплитуды звука ядра за 5 с (0 = ядро молчит) */
static uint32_t g_pf_rn, g_pf_rms, g_pf_sn, g_pf_sms, g_pf_rmax, g_pf_smax;   /* v1.29: время ядра отдельно для кадров с отрисовкой (r) и пропущенных ядром (s) */
static uint32_t g_pf_audio, g_pf_idle, g_pf_drop, g_pf_maxfr, g_pf_ticks;
/* --- v1.8 --- */
static int g_mode = 1;                          /* 0 = таймер, 1 = поток (emu.cfg: mode=); по умолчанию 1 с автоматическим откатом на 0 после сбоя */
static int g_ahead = 1;                         /* на сколько кадров вперёд можно уходить (таймерный режим) */
static int g_slice = 40;                        /* максимум мс внутри одного tick (таймерный режим) */
static volatile int g_quit = 0, g_thr_ack = 0, g_thr_done = 0; static int g_thr_started = 0;
static void (*g_skipfn)(int) = NULL; static int g_pace = 0, g_pace_cfg = 1;   /* v1.40: ровные 40 кадров/с: эмулятор сам выбирает, какой кадр ядро рисует */
static int (*g_fnew)(void) = NULL;               /* jx_core_frame_new из ядра: 1 = кадр новый (иначе не перерисовываем) */
static int g_as_on = 1, g_as_max = 3, g_as_level = 0;      /* автопропуск кадров: уровень = сколько кадров из (уровень+1) пропускать в ядре */
static const char *g_as_fk = NULL, *g_as_ik = NULL;        /* ключи опций ядра: «режим пропуска» и «интервал» */
static uint32_t g_as_w0 = 0, g_as_wf = 0, g_as_busy = 0; static int g_as_hold = 0, g_as_has = 0;
static int g_keydev_on = 1, g_kd_inject = 0, g_ks_off = 0;   /* по умолчанию ВЫКЛ: чтение /dev/key параллельно с msg_serv может красть события; включать только после теста кнопок */
static volatile int g_kd_active;
static void keydev_poll(void);
static pthread_t g_tid;
static uint32_t g_t0 = 0, g_prod = 0, g_fps = 60;   /* база времени и число выданных логических кадров */
static int g_resync = 1;
static uint32_t g_sram_last_ms = 0; static uint8_t *g_sram_copy = NULL; static size_t g_sram_copy_n = 0;
static int (*g_o_count)(void) = NULL; static const jx_option *(*g_o_get)(int) = NULL; static int (*g_o_set)(const char *, const char *) = NULL;
static size_t (*g_s_size)(void) = NULL; static void *(*g_s_data)(void) = NULL;
static int g_mem_sys = 0; static char g_corebase[48]; static int g_flag_set = 0;
#define MODE1_FLAG "/mnt/card/jellix/mode1_running.flag"
static int g_zero_copy_ok = 1;
extern void *sys_mem_allocate(unsigned int size, unsigned int mem_flag);
extern int sys_mem_free(char *pbuf);
#define JX_MEM_WB 0x4u                         /* WRITE_BACK_MEM (act_mem.h): кэшируемая память */
#define JX_MEM_WTA 0x6u                        /* WRITE_THROUGH_ALLOC */

extern void (*g_hal_log_hook)(const char *);
static void L(const char *s)
{
    FILE *f; char tb[24]; char buf[200];
    if (g_nlog >= 400) return;
    snprintf(tb, sizeof tb, "[%u] ", (unsigned)act_hal_now_ms());
    snprintf(buf, sizeof buf, "%s%s\n", tb, s);
    f = fopen(LOGF, g_nlog == 0 ? "wb" : "ab");
    g_nlog++;
    if (f) { fwrite(buf, 1, strlen(buf), f); fclose(f); }
}
static void Lf(const char *a, unsigned v) { char b[160]; snprintf(b, sizeof b, "%s %u", a, v); L(b); }
/* /dev/fb ioctl 0x4678 = {индекс blending-area, color_key, alpha}. Штатный GUI создаёт область 0 с color_key=0, alpha=200 (по дизассемблеру gui.so от ChatGPT). */
static int g_fbfd = -1;
static void fb_blend(int ck_off, int alpha, const char *what)
{
    int arg[3], rc;
    if (g_fbfd < 0) g_fbfd = open("/dev/fb", 2);
    if (g_fbfd < 0) { Lf("opaque: open /dev/fb failed", (unsigned)g_fbfd); return; }
    arg[0] = 0; arg[1] = ck_off ? -1 : 0; arg[2] = alpha;
    rc = ioctl(g_fbfd, 0x4678, (int)(uintptr_t)arg);
    { char b[120]; snprintf(b, sizeof b, "opaque: %s ioctl 0x4678 {0,key=%d,alpha=%d} -> %d", what, arg[1], arg[2], rc); L(b); }
}
static void opaque_apply(void)
{
    if (g_opaque <= 0) return;
    if (g_opaque == 1) fb_blend(0, 255, "apply");
    else if (g_opaque == 2) { fb_blend(1, 255, "apply"); g_hal_fix_black = 0; L("opaque: fixblack отключён (color-key выключен)"); }
    else fb_blend(1, 200, "apply");
}
static void opaque_restore(void)
{
    if (g_opaque > 0) fb_blend(0, 200, "restore");
    if (g_fbfd >= 0) { close(g_fbfd); g_fbfd = -1; }
}
static void core_log(int lv, const char *m) { char b[160]; snprintf(b, sizeof b, "core[%d] %s", lv, m); L(b); }

static void present(void) { if (g_dc) act_hal_video_present(&g_hal, &g_fb); }

/* ---------- файлы ---------- */
static void base_name(const char *p, char *out, size_t cap)
{
    const char *s = strrchr(p, '/'); char *d; size_t n;
    s = s ? s + 1 : p; snprintf(out, cap, "%s", s);
    d = strrchr(out, '.'); if (d) *d = 0;
    for (n = 0; out[n]; n++) if (out[n] == ' ' || out[n] == '"') out[n] = '_';
}
static void sav_path(char *o, size_t c, const char *dir, const char *ext) { snprintf(o, c, "/mnt/card/jellix/%s/%s.%s", dir, g_name, ext); }
static int write_file(const char *p, const uint8_t *b, size_t n)
{
    FILE *f = fopen(p, "wb"); size_t w;
    if (!f) return -1;
    w = fwrite(b, 1, n, f); fclose(f); return w == n ? 0 : -1;
}
static uint8_t *read_file(const char *p, size_t *n)
{
    FILE *f = fopen(p, "rb"); long sz; uint8_t *b;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz <= 0) { fclose(f); return NULL; }
    b = (uint8_t *)malloc((size_t)sz);
    if (!b) { fclose(f); return NULL; }
    if (fread(b, 1, (size_t)sz, f) != (size_t)sz) { free(b); fclose(f); return NULL; }
    fclose(f); *n = (size_t)sz; return b;
}
/* SRAM: поддерживаются оба вида экспорта — старый (jx_core_gb_sram/_load_sram у gb.so) и новый (jx_core_sram_size/_data у nes_qn, snes, md). */
static int sram_get(uint8_t **p, size_t *n)
{
    if (g_sram_get) return g_sram_get(p, n);
    if (g_s_size && g_s_data) { size_t sz = g_s_size(); void *d = g_s_data(); if (sz && d) { *p = (uint8_t *)d; *n = sz; return 0; } }
    return -1;
}
static void sram_save(void)
{
    uint8_t *p = NULL; size_t n = 0; char path[200];
    if (!g_api || sram_get(&p, &n) != 0 || !p || n == 0) return;
    if (g_sram_copy && g_sram_copy_n == n && memcmp(p, g_sram_copy, n) == 0) { L("sram unchanged: not written"); return; }   /* md/snes: SRAM может быть «включена» без игры её использующей — не плодим пустые .sav */
    sav_path(path, sizeof path, "saves", "sav");
    L(write_file(path, p, n) == 0 ? "sram saved" : "sram save FAILED");
    if (g_sram_copy && g_sram_copy_n == n) memcpy(g_sram_copy, p, n);
}
static void sram_load(void)
{
    char path[200]; size_t n = 0; uint8_t *b, *p = NULL; size_t cur = 0;
    sav_path(path, sizeof path, "saves", "sav");
    b = read_file(path, &n);
    if (g_sram_put) { if (b) Lf("sram load rc", (unsigned)g_sram_put(b, n)); if (b) free(b); b = NULL; }
    if (sram_get(&p, &cur) != 0 || !p || !cur) { if (b) free(b); return; }
    if (b) { memcpy(p, b, n < cur ? n : cur); Lf("sram loaded bytes", (unsigned)(n < cur ? n : cur)); free(b); }
    g_sram_copy = (uint8_t *)malloc(cur);                    /* снимок для автосохранения и для «не писать, если не менялась» */
    if (g_sram_copy) { memcpy(g_sram_copy, p, cur); g_sram_copy_n = cur; }
}
/* автосохранение: раз в 30 с, только если SRAM изменилась (защита от потери сейва при сбое питания/зависании) */
static void sram_autosave(uint32_t now)
{
    uint8_t *p = NULL; size_t n = 0;
    if (now - g_sram_last_ms < 30000u) return;
    g_sram_last_ms = now;
    if (!g_sram_copy || sram_get(&p, &n) != 0 || n != g_sram_copy_n) return;
    if (memcmp(p, g_sram_copy, n) != 0) sram_save();
}
static void state_op(int save)
{
    char path[200]; size_t sz = g_api->state_size(); uint8_t *b;
    sav_path(path, sizeof path, "states", "state");
    if (sz == 0) { snprintf(g_msg, sizeof g_msg, "НЕТ СОСТОЯНИЙ"); return; }
    if (save) {
        b = (uint8_t *)malloc(sz);
        if (b && g_api->state_save(b, sz) == 0 && write_file(path, b, sz) == 0) snprintf(g_msg, sizeof g_msg, "СОХРАНЕНО");
        else snprintf(g_msg, sizeof g_msg, "ОШИБКА СОХРАНЕНИЯ");
        if (b) free(b);
    } else {
        size_t n = 0; b = read_file(path, &n);
        if (b && g_api->state_load(b, n) == 0) snprintf(g_msg, sizeof g_msg, "ЗАГРУЖЕНО");
        else snprintf(g_msg, sizeof g_msg, "НЕТ СОХРАНЕНИЯ");
        if (b) free(b);
    }
    g_msg_until = act_hal_now_ms() + 1500u; L(g_msg);
}


/* ---------- память: большие блоки (SNES 20 МБ, MD 8 МБ) malloc не даёт (проверено: 4 МБ в NanoJava не выделялось) — берём sys_mem_allocate (SDK: act_mem.h) ---------- */
static void *big_alloc(size_t n, int *via_sys)
{
    void *p = NULL; *via_sys = 0;
    if (n <= 256u * 1024u) { p = malloc(n); if (p) return p; }   /* v1.30: всё крупнее — в sys_mem, иначе куча malloc кончается и pthread_create даёт rc 11 (NES: 3 МБ из malloc -> нет потоков звука/кнопок) */
    p = sys_mem_allocate((unsigned)n, JX_MEM_WB);
    if (p) { *via_sys = 1; return p; }
    p = sys_mem_allocate((unsigned)n, JX_MEM_WTA);
    if (p) { *via_sys = 2; return p; }
    if (n > 256u * 1024u) p = malloc(n);
    return p;
}

/* ---------- v1.35: membench=1 в emu.cfg — замер памяти до загрузки ядра (результат только в emulator_log.txt) ---------- */
static int cfg_membench = 0;
static void mb_wbinv(volatile uint8_t *a, unsigned n)
{
    unsigned i; for (i = 0; i < n; i += 32) __asm__ volatile("cache 0x15, 0(%0)" :: "r"(a + i));
    __asm__ volatile("sync");
}
static uint32_t mb_run(volatile uint32_t *w, unsigned nw, int rnd)
{
    uint32_t t0 = act_hal_now_ms(), x = 12345, acc = 0; unsigned i, r;
    for (r = 0; r < 8; r++) {
        if (!rnd) for (i = 0; i < nw; i++) acc += w[i];
        else for (i = 0; i < nw; i++) { x = x * 1664525u + 1013904223u; acc += w[(x >> 8) & (nw - 1)]; }
    }
    if (acc == 0xdeadbeefu) L("x");
    return act_hal_now_ms() - t0;
}

static void membench_fbo(void)
{   /* v1.36: запись кадра 480x320 в память, выделенную как слот FBO (флаг 10): 16 бит, 32 бита, memcpy, чтение */
    unsigned nw = 480u * 320u / 2u, i, r; char b[200];
    uint16_t *sl = (uint16_t *)sys_mem_allocate(0x96400u, 10);
    static uint32_t srcb[480 * 320 / 2]; uint32_t t[5];
    for (i = 0; i < nw; i++) srcb[i] = i * 2654435761u;
    snprintf(b, sizeof b, "mb fbo slot -> 0x%x", (unsigned)(unsigned long)sl); L(b);
    if (!sl) return;
    { uint32_t t0 = act_hal_now_ms(); for (r = 0; r < 8; r++) { volatile uint16_t *d = sl; const uint16_t *s = (const uint16_t *)srcb; for (i = 0; i < nw * 2; i++) d[i] = s[i]; } t[0] = act_hal_now_ms() - t0; }
    { uint32_t t0 = act_hal_now_ms(); for (r = 0; r < 8; r++) { volatile uint32_t *d = (volatile uint32_t *)sl; for (i = 0; i < nw; i++) d[i] = srcb[i]; } t[1] = act_hal_now_ms() - t0; }
    { uint32_t t0 = act_hal_now_ms(); for (r = 0; r < 8; r++) memcpy(sl, srcb, nw * 4u); t[2] = act_hal_now_ms() - t0; }
    { uint32_t t0 = act_hal_now_ms(), acc = 0; for (r = 0; r < 8; r++) { volatile uint32_t *d = (volatile uint32_t *)sl; for (i = 0; i < nw; i++) acc += d[i]; } t[3] = act_hal_now_ms() - t0; if (acc == 0x12345u) L("x"); }
    { uint32_t t0 = act_hal_now_ms(); for (r = 0; r < 8; r++) { volatile uint32_t *d = (volatile uint32_t *)sl; for (i = 0; i + 4 <= nw; i += 4) { uint32_t a = srcb[i], b2 = srcb[i+1], c = srcb[i+2], e = srcb[i+3]; d[i] = a; d[i+1] = b2; d[i+2] = c; d[i+3] = e; } } t[4] = act_hal_now_ms() - t0; }
    snprintf(b, sizeof b, "mb fbo ms per 8 frames(300KB): wr16=%u wr32=%u memcpy=%u rd32=%u wr32x4=%u", (unsigned)t[0], (unsigned)t[1], (unsigned)t[2], (unsigned)t[3], (unsigned)t[4]); L(b);
    sys_mem_free((char *)sl);
}
static void membench(void)
{
    membench_fbo();
    static const int fl[] = { 0x4, 0x6 };
    unsigned k; char b[160];
    for (k = 0; k < sizeof fl / sizeof fl[0]; k++) {
        unsigned char *p = (unsigned char *)sys_mem_allocate(1u << 20, fl[k]);
        snprintf(b, sizeof b, "mb flag 0x%x -> 0x%x", fl[k], (unsigned)(unsigned long)p); L(b);
        if (!p) continue;
        {
            unsigned long a = (unsigned long)p; volatile uint32_t *u = (volatile uint32_t *)p, *c;
            unsigned nw = (1u << 20) / 4, i; uint32_t t[8];
            for (i = 0; i < nw; i++) u[i] = i;
            t[0] = mb_run(u, nw, 0); t[1] = mb_run(u, nw, 1);
            c = (volatile uint32_t *)((a & 0x1fffffffu) | 0x80000000u);
            t[2] = mb_run(c, nw, 0); t[3] = mb_run(c, nw, 1);
            { uint32_t t0 = act_hal_now_ms(); for (i = 0; i < 4; i++) { unsigned j; for (j = 0; j < nw; j++) c[j] = j + i; } mb_wbinv((volatile uint8_t *)c, 1u << 20); t[4] = act_hal_now_ms() - t0; }
            { uint32_t t0 = act_hal_now_ms(); for (i = 0; i < 4; i++) { unsigned j; for (j = 0; j < nw; j++) u[j] = j + i; } t[5] = act_hal_now_ms() - t0; }
            snprintf(b, sizeof b, "mb 0x%x ms: seqU=%u rndU=%u seqC=%u rndC=%u wrC=%u wrU=%u (8x1MB rd, 4x1MB wr)", fl[k], (unsigned)t[0], (unsigned)t[1], (unsigned)t[2], (unsigned)t[3], (unsigned)t[4], (unsigned)t[5]); L(b);
        }
        sys_mem_free((char *)p);
    }
    L("mb done");
}

/* v1.37: sys_mem_allocate(WTA) отдаёт адрес в kseg1 (0xA...), т.е. НЕкэшируемый: чтение 26 МБ/с (замер membench, лог 135). Тот же физический блок через kseg0 (0x8...) кэшируется (чтение в ~4.7 раза быстрее). 
 * Перед переходом на кэшируемый адрес выбрасываем (hit-invalidate) возможные старые строки кэша этого блока, чтобы они не записались поверх данных. */
static int g_cacheview = 1;
static void *cacheify(void *p, size_t n)
{
    unsigned long a = (unsigned long)p, ca; unsigned long i;
    if (!g_cacheview || a < 0xA0000000ul || a >= 0xC0000000ul) return p;
    ca = (a & 0x1ffffffful) | 0x80000000ul;
    for (i = 0; i < n + 32; i += 32) __asm__ volatile("cache 0x11, 0(%0)" :: "r"(ca + i));
    __asm__ volatile("sync");
    return (void *)ca;
}
static size_t g_mem_nn = 0;
static int g_rom_sys = 0;
static uint8_t *read_big(const char *p, size_t *n, int *via_sys)
{
    FILE *f = fopen(p, "rb"); long sz; uint8_t *b; size_t done = 0;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz <= 0) { fclose(f); return NULL; }
    b = (uint8_t *)big_alloc((size_t)sz, via_sys);
    if (!b) { fclose(f); return NULL; }
    while (done < (size_t)sz) { size_t k = fread(b + done, 1, (size_t)sz - done > 65536u ? 65536u : (size_t)sz - done, f); if (k == 0) break; done += k; }
    fclose(f);
    if (done != (size_t)sz) { if (*via_sys) sys_mem_free((char *)b); else free(b); return NULL; }
    *n = (size_t)sz; if (*via_sys == 2) b = (uint8_t *)cacheify(b, (size_t)sz); return b;
}


static void cache_release_all(void)
{   /* v1.37: вернуть данные из кэша в память до выхода: иначе «грязные» строки записались бы позже поверх чужих данных */
    unsigned long i, a;
    if (g_mem && g_mem_sys == 2 && (unsigned long)g_mem >= 0x80000000ul && (unsigned long)g_mem < 0xA0000000ul) { a = (unsigned long)g_mem; for (i = 0; i < g_mem_nn + 32; i += 32) __asm__ volatile("cache 0x15, 0(%0)" :: "r"(a + i)); }
    if (g_rom && g_rom_sys == 2 && (unsigned long)g_rom >= 0x80000000ul && (unsigned long)g_rom < 0xA0000000ul) { a = (unsigned long)g_rom; for (i = 0; i < g_rom_n + 32; i += 32) __asm__ volatile("cache 0x15, 0(%0)" :: "r"(a + i)); }
    __asm__ volatile("sync");
}

/* ---------- тактовая частота DDR: как штатный emulator.app (set_ddr_clk/clear_ddr_clk, дизассемблер): /dev/pm, ioctl 15 (тип), 16 (текущее), 17 (установить); значение 9 ---------- */
static int g_ddr_saved = -1, g_ddr_on = 0;
static void ddr_boost(int on)
{
    int fd, type = -1, cur = -1, val;
    fd = open("/dev/pm", 2);
    if (fd < 0) { L("ddr: open /dev/pm failed"); return; }
    if (on) {
        int r1 = ioctl(fd, 15, (unsigned long)&type), r2 = ioctl(fd, 16, (unsigned long)&cur);
        { char ddb[120]; snprintf(ddb, sizeof ddb, "ddr: type=%d(rc %d) cur=%d(rc %d)", type, r1, cur, r2); L(ddb); }
        if (r2 == 0) g_ddr_saved = cur;
        val = 9;
        { int r3 = ioctl(fd, 17, (unsigned long)&val); Lf("ddr set 9 rc", (unsigned)r3); g_ddr_on = (r3 == 0); }
    } else if (g_ddr_on && g_ddr_saved >= 0) {
        val = g_ddr_saved; Lf("ddr restore rc", (unsigned)ioctl(fd, 17, (unsigned long)&val)); g_ddr_on = 0;
    }
    close(fd);
}

/* ---------- /mnt/card/jellix/emu.cfg: mode=0|1 ahead=0..3 slice=10..100 view=0..3 zerocopy=0|1 ddr=0|1 clk_min= clk_max= ---------- */
extern int g_ao_p32, g_ao_p33, g_ao_ring;
static int cfg_ddr = 1, cfg_clk_min = -1, cfg_clk_max = -1, cfg_view = -1;
static void load_emu_cfg(void)
{
    static char sb[8192]; FILE *sf = fopen("/mnt/card/jellix/emu.cfg", "rb"); size_t sn = 0; char *line, *nx;
    if (!sf) { L("emu.cfg: none (defaults)"); return; }
    sn = fread(sb, 1, sizeof sb - 1, sf); fclose(sf); sb[sn] = 0;
    for (line = sb; *line; line = nx) {
        char *eq; nx = strchr(line, '\n'); if (nx) *nx++ = 0; else nx = line + strlen(line);
        if (line[0] == '#' || !(eq = strchr(line, '='))) continue;
        *eq++ = 0;
        if (!strcmp(line, "mode")) g_mode = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "ahead")) g_ahead = atoi(eq);
        else if (!strcmp(line, "slice")) g_slice = atoi(eq);
        else if (!strcmp(line, "view")) cfg_view = atoi(eq);
        else if (!strcmp(line, "audio_gain")) { g_again = atoi(eq); if (g_again < 10) g_again = 10; if (g_again > 100) g_again = 100; }
        else if (!strcmp(line, "keydev")) g_keydev_on = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "bars")) { g_barev = atoi(eq); if (g_barev < 1) g_barev = 1; }
        else if (!strcmp(line, "fps")) g_hud_on = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "autoskip")) g_as_on = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "maxskip")) { g_as_max = atoi(eq); if (g_as_max < 0) g_as_max = 0; if (g_as_max > 3) g_as_max = 3; }
        else if (!strcmp(line, "fixblack")) g_hal_fix_black = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "opaque")) g_opaque = atoi(eq);
        else if (!strcmp(line, "fbout")) g_fbout = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "fbhw")) g_fbhw = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "audio_thread")) g_ao_thread = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "audio_prefill")) { int v = atoi(eq); if (v >= 1 && v <= 4) g_ao_prefill = v; }
        else if (!strcmp(line, "audio_mono")) g_amono = atoi(eq);
        else if (!strcmp(line, "audio_lp")) g_alp = atoi(eq);
        else if (!strcmp(line, "audio_p32")) { int v = (int)strtol(eq, 0, 0); if (v >= 1 && v <= 0x2000) g_ao_p32 = v; }
        else if (!strcmp(line, "audio_ring")) { int v = atoi(eq); if (v >= 1 && v <= 6) g_ao_ring = v; }
        else if (!strcmp(line, "audio_p33")) { int v = atoi(eq); if (v >= 1 && v <= 16) g_ao_p33 = v; }
        else if (!strcmp(line, "zerocopy")) g_zero_copy_ok = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "direct")) g_direct_on = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "cacheview")) g_cacheview = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "dispthread")) g_hal_disp_thread = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "pace40")) g_pace_cfg = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "membench")) cfg_membench = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "ddr")) cfg_ddr = atoi(eq) ? 1 : 0;
        else if (!strcmp(line, "clk_min")) cfg_clk_min = atoi(eq);
        else if (!strcmp(line, "clk_max")) cfg_clk_max = atoi(eq);
    }
    if (g_ahead < 0) g_ahead = 0; if (g_ahead > 3) g_ahead = 3;
    if (g_slice < 10) g_slice = 10; if (g_slice > 100) g_slice = 100;
    { char cb[160]; snprintf(cb, sizeof cb, "emu.cfg: mode=%d ahead=%d slice=%d view=%d zerocopy=%d ddr=%d clk=%d..%d", g_mode, g_ahead, g_slice, cfg_view, g_zero_copy_ok, cfg_ddr, cfg_clk_min, cfg_clk_max); L(cb); }
}
/* настройки ядра: /mnt/card/jellix/core_opts.cfg, строки «<имя_ядра>.<ключ>=<значение>», имя_ядра = имя файла .so без расширения */
static void apply_core_opts(void)
{
    char sb[3000]; FILE *sf; size_t sn, bl; char *line, *nx; int applied = 0;
    if (g_o_count) { char ob[200]; int i, n = g_o_count(); Lf("core options", (unsigned)n); for (i = 0; i < n && i < 16; i++) { const jx_option *o = g_o_get(i); if (o) { snprintf(ob, sizeof ob, "  opt %s=%s [%s]", o->key, o->current, o->values); L(ob); } } }
    sf = fopen("/mnt/card/jellix/core_opts.cfg", "rb");
    if (!sf || !g_o_set) { if (sf) fclose(sf); return; }
    sn = fread(sb, 1, sizeof sb - 1, sf); fclose(sf); sb[sn] = 0; bl = strlen(g_corebase);
    for (line = sb; *line; line = nx) {
        char *eq; nx = strchr(line, '\n'); if (nx) *nx++ = 0; else nx = line + strlen(line);
        { size_t k = strlen(line); while (k && (line[k - 1] == '\r' || line[k - 1] == ' ')) line[--k] = 0; }
        if (line[0] == '#' || strncmp(line, g_corebase, bl) != 0 || line[bl] != '.' || !(eq = strchr(line, '='))) continue;
        *eq++ = 0;
        { int rc = g_o_set(line + bl + 1, eq); char ob[160]; snprintf(ob, sizeof ob, "opt set %s=%s rc=%d", line + bl + 1, eq, rc); L(ob); if (rc == 0) applied++; }
    }
    Lf("core options applied", (unsigned)applied);
}

/* ---------- экран ---------- */
/* Режимы показа (settings.cfg emu_view / emu.cfg view=): 0 — по высоте с сохранением пропорций; 1 — целочисленный масштаб (быстро, чётко);
 * 2 — на весь экран; 3 — без масштабирования (1:1, быстрее всего). Основное время кадра уходит на передачу пикселей на LCD. */
static void calc_geom(int w, int h)
{
    int k, x, y;
    if (g_view == 3) { g_dw = w; g_dh = h; }
    else if (g_view == 4) { int th = 240; if (th > h * 2) th = h * 2; g_dh = th; g_dw = w * th / h; if (g_dw > SW) { g_dw = SW; g_dh = h * SW / w; } }   /* компактный: высота ~240 — на треть меньше пикселей, быстрее вывод */
    else if (g_view == 2) { g_dw = SW; g_dh = SH; }
    else if (g_view == 0) { if (w * SH > h * SW) { g_dw = SW; g_dh = h * SW / w; } else { g_dh = SH; g_dw = w * SH / h; } }
    else { k = SW / w; if (SH / h < k) k = SH / h; if (k < 1) k = 1; g_dw = w * k; g_dh = h * k; }
    if (g_dw > SW) g_dw = SW;
    if (g_dh > SH) g_dh = SH;
    if (g_view != 3 && g_dw > 8) g_dw &= ~3;                       /* v1.22: ширина кратна 4 и смещение чётное — строки кадра выровнены по 4 байта (нечётные 457/11 были подозрением на медленный вывод) */
    g_ox = ((SW - g_dw) / 2) & ~1; g_oy = (SH - g_dh) / 2;
    g_vfb.w = g_dw; g_vfb.h = g_dh; g_vfb.stride = g_dw;
    for (x = 0; x < g_dw; x++) g_xmap[x] = x * w / g_dw;           /* карты считаются ОДИН раз на геометрию, а не на каждый кадр */
    for (y = 0; y < g_dh; y++) g_ymap[y] = y * h / g_dh;
    g_geo_w = w; g_geo_h = h; g_geo_view = g_view; g_fullpush = 1;
    { char gb[96]; snprintf(gb, sizeof gb, "geometry src %dx%d -> %dx%d at %d,%d view=%d", w, h, g_dw, g_dh, g_ox, g_oy, g_view); L(gb); }
}
/* Подготовить кадр игры к выводу. Возвращает буфер для вывода: либо сам буфер ядра (масштаб 1:1, строка плотная — копирования нет),
 * либо g_vpx (масштаб/копия). Время идёт в g_pf_scale. */
static const jx_fb *prepare_view(int hw)
{
    int w = 0, h = 0, st = 0, x, y; const uint16_t *v; uint32_t t0 = act_hal_now_ms(); const jx_fb *out;
    v = g_api->video(&w, &h, &st);
    if (!v || w <= 0 || h <= 0) return NULL;
    if (w != g_geo_w || h != g_geo_h || g_view != g_geo_view) calc_geom(w, h);
    g_hw_raw = 0;
    if (hw && g_hal_fbo_on && g_fbhw) { g_pfb.px = (uint16_t *)v; g_pfb.w = w; g_pfb.h = h; g_pfb.stride = st; g_hw_raw = 1; g_pf_scale += act_hal_now_ms() - t0; return &g_pfb; }
    if (g_dw == w && g_dh == h) {
        if (st == w && g_zero_copy_ok) { g_pfb.px = (uint16_t *)v; g_pfb.w = w; g_pfb.h = h; g_pfb.stride = w; out = &g_pfb; }
        else { for (y = 0; y < h; y++) memcpy(g_vpx + (size_t)y * w, v + (size_t)y * st, (size_t)w * 2u); out = &g_vfb; }
    } else if (g_dw == 2 * w && g_dh == 2 * h) {            /* быстрый путь x2: пиксель удваивается одной 32-битной записью, строка копируется целиком */
        for (y = 0; y < h; y++) {
            const uint16_t *src = v + (size_t)y * st; uint32_t *d0 = (uint32_t *)(g_vpx + (size_t)(2 * y) * g_dw);
            for (x = 0; x < w; x += 2) { uint32_t p0 = src[x], p1 = src[x + 1]; d0[x] = p0 | (p0 << 16); d0[x + 1] = p1 | (p1 << 16); }
            memcpy(g_vpx + (size_t)(2 * y + 1) * g_dw, g_vpx + (size_t)(2 * y) * g_dw, (size_t)g_dw * 2u);
        }
        out = &g_vfb;
    } else {
        static jx_fb sfb;
        uint16_t *sl = (g_direct_on && g_dw == SW) ? act_hal_fbo_begin(0, g_oy, g_dw, g_dh) : NULL;
        if (sl && w <= 512) {   /* v1.36: строка масштабируется в кэшируемый буфер и пишется в слот FBO 32-битными словами */
            static uint16_t line[512]; static uint32_t row[SW / 2]; int prev = -1, k, n2 = g_dw >> 1;
            for (y = 0; y < g_dh; y++) {
                uint32_t *d32 = (uint32_t *)(sl + (size_t)y * SW);
                if (g_ymap[y] != prev) {
                    const uint16_t *src = v + (size_t)g_ymap[y] * (size_t)st;
                    if (!(((size_t)src) & 3u) && !(w & 1)) { const uint32_t *s32 = (const uint32_t *)src; uint32_t *l32 = (uint32_t *)line; int n3 = w >> 1; for (k = 0; k < n3; k++) l32[k] = s32[k]; }
                    else memcpy(line, src, (size_t)w * 2u);
                    for (k = 0; k < n2; k++) row[k] = (uint32_t)line[g_xmap[2 * k]] | ((uint32_t)line[g_xmap[2 * k + 1]] << 16);
                    prev = g_ymap[y];
                }
                for (k = 0; k + 4 <= n2; k += 4) { uint32_t a = row[k], b = row[k + 1], c = row[k + 2], d = row[k + 3]; d32[k] = a; d32[k + 1] = b; d32[k + 2] = c; d32[k + 3] = d; }
                for (; k < n2; k++) d32[k] = row[k];
            }
            sfb.px = sl; sfb.w = g_dw; sfb.h = g_dh; sfb.stride = SW;
            out = &sfb; goto scaled;
        }
        for (y = 0; y < g_dh; y++) {
            uint16_t *dst = g_vpx + (size_t)y * g_dw;
            if (y > 0 && g_ymap[y] == g_ymap[y - 1]) { memcpy(dst, dst - g_dw, (size_t)g_dw * 2u); continue; }
            {   /* строку-источник читаем ОДИН раз (память ядра медленная на чтение) в маленький кэшируемый буфер, дальше масштабируем из него */
                const uint16_t *src = v + (size_t)g_ymap[y] * (size_t)st;
                if (w <= 512) {
                    static uint16_t line[512];
                    if (!(((size_t)src) & 3u) && !(w & 1)) { const uint32_t *s32 = (const uint32_t *)src; uint32_t *l32 = (uint32_t *)line; int k, n2 = w >> 1; for (k = 0; k < n2; k++) l32[k] = s32[k]; }
                    else memcpy(line, src, (size_t)w * 2u);
                    for (x = 0; x < g_dw; x++) dst[x] = line[g_xmap[x]];
                } else for (x = 0; x < g_dw; x++) dst[x] = src[g_xmap[x]];
            }
        }
        out = &g_vfb;
    }
scaled:
    g_pf_scale += act_hal_now_ms() - t0;
    return out;
}
static void draw_text_c(act_canvas *c, int cx, int y, int s, unsigned short col, const char *t)
{
    int n = 0, k; for (k = 0; t[k]; k++) if (((unsigned char)t[k] & 0xC0u) != 0x80u) n++;
    act_cv_text(c, cx - n * 3 * s, y, s, col, t);
}
static int g_menu = 0, g_osel = 0, g_oscroll = 0;           /* 0 — главное меню паузы, 1 — настройки ядра */
/* Действия пунктов меню паузы */
enum { MA_CONT, MA_SAVE, MA_LOAD, MA_VIEW, MA_GAIN, MA_CORE, MA_EXIT };
static int menu_acts(int *acts)
{
    int n = 0;
    acts[n++] = MA_CONT; acts[n++] = MA_SAVE; acts[n++] = MA_LOAD; acts[n++] = MA_VIEW; acts[n++] = MA_GAIN;
    if (g_o_count && g_o_count() > 0) acts[n++] = MA_CORE;
    acts[n++] = MA_EXIT; return n;
}
static int menu_count(void) { int a[8]; return menu_acts(a); }
static const char *view_name(void) { return g_view == 0 ? "ПО ВЫСОТЕ" : g_view == 1 ? "ЦЕЛЫЙ МАСШТАБ" : g_view == 2 ? "НА ВЕСЬ ЭКРАН" : g_view == 4 ? "КОМПАКТНЫЙ 240" : "1:1"; }
static void menu_label(int act, char *out, size_t cap)
{
    switch (act) {
    case MA_CONT: snprintf(out, cap, "ПРОДОЛЖИТЬ"); break;
    case MA_SAVE: snprintf(out, cap, "СОХРАНИТЬ СОСТОЯНИЕ"); break;
    case MA_LOAD: snprintf(out, cap, "ЗАГРУЗИТЬ СОСТОЯНИЕ"); break;
    case MA_VIEW: snprintf(out, cap, "ЭКРАН: %s", view_name()); break;
    case MA_GAIN: snprintf(out, cap, "ГРОМКОСТЬ ИГРЫ: %d%%", g_again); break;
    case MA_CORE: snprintf(out, cap, "НАСТРОЙКИ ЭМУЛЯТОРА"); break;
    default: snprintf(out, cap, "ВЫХОД В МЕНЮ"); break;
    }
}
/* Русские названия и пояснения настроек ядер */
typedef struct { const char *key, *name, *desc; } ru_opt_t;
static const ru_opt_t RU_OPTS[] = {
    { "snes9x2002_frameskip", "ПРОПУСК КАДРОВ", "ВЫКЛ: каждый кадр. АВТО: пропуск при тормозах (быстрее)" },
    { "snes9x2002_frameskip_threshold", "ПОРОГ ПРОПУСКА", "для режима по порогу: чем больше, тем реже пропуск" },
    { "snes9x2002_frameskip_interval", "ИНТЕРВАЛ ПРОПУСКА", "для фикс. режима: сколько кадров пропускать подряд" },
    { "snes9x2002_transparency", "ПРОЗРАЧНОСТЬ", "эффекты прозрачности. ВЫКЛ - заметно быстрее" },
    { "snes9x2002_low_pass_filter", "ФИЛЬТР ЗВУКА", "смягчает резкий звук, но приглушает его" },
    { "snes9x2002_low_pass_range", "СИЛА ФИЛЬТРА", "насколько сильно приглушать звук" },
    { "snes9x2002_overclock_cycles", "РАЗГОН ПРОЦЕССОРА ИГРЫ", "убирает замедления в играх, но не ускоряет саму консоль" },
    { "frameskip", "ПРОПУСК КАДРОВ", "0 - без пропуска. Больше - быстрее, но картинка рвётся" },
    { "overscan", "ОБРЕЗКА КРАЁВ", "обрезать 8 строк сверху и снизу - чуть быстрее" },
    { "sprite_limit", "ЛИМИТ СПРАЙТОВ", "8 - как на приставке (мерцание). Без лимита - чище, но медленнее" },
    { "equalizer", "ТЕМБР ЗВУКА", "NES / FAMICOM / TV / FLAT - окраска звука" },
    { "region", "РЕГИОН", "США, Европа, Япония или авто" },
    { "pad", "ГЕЙМПАД", "6-кнопочный или 3-кнопочный" },
    { "sound_rate", "ЧАСТОТА ЗВУКА", "меньше - быстрее, но звук глуше" },
    { "overclock_68k", "РАЗГОН 68K", "убирает замедления в играх, но нагружает процессор" },
};
static const ru_opt_t *ru_opt(const char *key)
{
    size_t i, kl = strlen(key);
    for (i = 0; i < sizeof RU_OPTS / sizeof RU_OPTS[0]; i++) {
        size_t rl = strlen(RU_OPTS[i].key);
        if (!strcmp(key, RU_OPTS[i].key)) return &RU_OPTS[i];
        if (kl > rl && !strcmp(key + kl - rl, RU_OPTS[i].key) && key[kl - rl - 1] == '_') return &RU_OPTS[i];
    }
    return NULL;
}
static const char *ru_val(const char *v)
{
    static const char *const T[][2] = { { "disabled", "ВЫКЛ" }, { "enabled", "ВКЛ" }, { "off", "ВЫКЛ" }, { "on", "ВКЛ" }, { "auto", "АВТО" },
        { "auto_threshold", "ПО ПОРОГУ" }, { "fixed_interval", "ФИКСИРОВАННО" }, { "compatible", "СОВМЕСТИМО" }, { "max", "МАКС" },
        { "unlimited", "БЕЗ ЛИМИТА" }, { "crop8", "ОБРЕЗАТЬ 8" }, { "6button", "6 КНОПОК" }, { "3button", "3 КНОПКИ" }, { "us", "США" }, { "eu", "ЕВРОПА" }, { "jp", "ЯПОНИЯ" } };
    size_t i; if (!v) return "?";
    for (i = 0; i < sizeof T / sizeof T[0]; i++) if (!strcmp(v, T[i][0])) return T[i][1];
    return v;
}
static void draw_overlay(void)
{
    act_canvas cv; int i, acts[8], n = menu_acts(acts);
    cv.px = g_px; cv.w = SW; cv.h = SH;
    if (g_pause && g_menu == 0) {
        int top = 160 - (n * 28 + 50) / 2;
        act_cv_fill(&cv, 70, top, 340, n * 28 + 50, ACT_RGB565(20, 28, 44));
        act_cv_fill(&cv, 70, top, 340, 2, ACT_RGB565(90, 200, 190)); act_cv_fill(&cv, 70, top + n * 28 + 48, 340, 2, ACT_RGB565(90, 200, 190));
        draw_text_c(&cv, 240, top + 8, 2, ACT_RGB565(200, 230, 255), "ПАУЗА");
        for (i = 0; i < n; i++) {
            char lb[64]; menu_label(acts[i], lb, sizeof lb);
            if (i == g_sel) act_cv_fill(&cv, 80, top + 32 + i * 28, 320, 24, ACT_RGB565(40, 90, 150));
            draw_text_c(&cv, 240, top + 37 + i * 28, 2, ACT_RGB565(255, 255, 255), lb);
        }
    } else if (g_pause && g_menu == 1 && g_o_count) {
        int cnt = g_o_count(), vis = cnt < 6 ? cnt : 6;
        const jx_option *so = g_o_get(g_osel); const ru_opt_t *ro = so ? ru_opt(so->key) : NULL;
        act_cv_fill(&cv, 20, 24, 440, 272, ACT_RGB565(20, 28, 44));
        act_cv_fill(&cv, 20, 24, 440, 2, ACT_RGB565(90, 200, 190));
        draw_text_c(&cv, 240, 34, 2, ACT_RGB565(200, 230, 255), "НАСТРОЙКИ ЭМУЛЯТОРА");
        for (i = 0; i < vis; i++) {
            int k = g_oscroll + i; const jx_option *o; const ru_opt_t *r; char line[120];
            if (k >= cnt) break;
            o = g_o_get(k); if (!o) continue;
            r = ru_opt(o->key);
            if (k == g_osel) act_cv_fill(&cv, 28, 58 + i * 26, 424, 22, ACT_RGB565(40, 90, 150));
            snprintf(line, sizeof line, "%s: %s", r ? r->name : o->key, ru_val(o->current));
            act_cv_text(&cv, 36, 62 + i * 26, 2, ACT_RGB565(255, 255, 255), line);
        }
        act_cv_text(&cv, 28, 222, 1, ACT_RGB565(255, 220, 120), ro ? ro->desc : "");
        act_cv_text(&cv, 28, 270, 1, ACT_RGB565(160, 200, 220), "ВЛЕВО/ВПРАВО - ЗНАЧЕНИЕ    B - НАЗАД");
    }
    if (g_msg[0] && act_hal_now_ms() < g_msg_until) {
        act_cv_fill(&cv, 120, 8, 240, 22, ACT_RGB565(20, 28, 44));
        draw_text_c(&cv, 240, 12, 2, ACT_RGB565(255, 220, 120), g_msg);
    }
}
static void kv_save(const char *path, const char *key, int val)
{   /* заменить/добавить строку key=val в простом конфиге */
    static char buf[4000], out[4200]; FILE *f; size_t n = 0, ol = 0, kl = strlen(key); char *line, *nx;
    f = fopen(path, "rb"); if (f) { n = fread(buf, 1, sizeof buf - 1, f); fclose(f); } buf[n] = 0;
    for (line = buf; *line; line = nx) {
        size_t ll; nx = strchr(line, '\n'); if (nx) *nx++ = 0; else nx = line + strlen(line);
        if (!strncmp(line, key, kl) && line[kl] == '=') continue;
        ll = strlen(line); if (ll && ol + ll + 2 < sizeof out) { memcpy(out + ol, line, ll); ol += ll; out[ol++] = '\n'; }
    }
    { char nl[64]; int k = snprintf(nl, sizeof nl, "%s=%d\n", key, val); if (k > 0 && ol + (size_t)k < sizeof out) { memcpy(out + ol, nl, (size_t)k); ol += (size_t)k; } }
    f = fopen(path, "wb"); if (f) { fwrite(out, 1, ol, f); fclose(f); }
}
static void opt_save(const char *key, const char *val)
{   /* core_opts.cfg: заменить/добавить строку «<ядро>.<ключ>=<значение>» */
    static char buf[4000], out[4400]; FILE *f; size_t n = 0, bl = strlen(g_corebase), ol = 0; char *line, *nx;
    f = fopen("/mnt/card/jellix/core_opts.cfg", "rb"); if (f) { n = fread(buf, 1, sizeof buf - 1, f); fclose(f); } buf[n] = 0;
    for (line = buf; *line; line = nx) {
        size_t ll; nx = strchr(line, '\n'); if (nx) *nx++ = 0; else nx = line + strlen(line);
        if (!strncmp(line, g_corebase, bl) && line[bl] == '.' && !strncmp(line + bl + 1, key, strlen(key)) && line[bl + 1 + strlen(key)] == '=') continue;
        ll = strlen(line); if (ol + ll + 2 < sizeof out) { memcpy(out + ol, line, ll); ol += ll; out[ol++] = '\n'; }
    }
    { char nl[100]; int k = snprintf(nl, sizeof nl, "%s.%s=%s\n", g_corebase, key, val); if (k > 0 && ol + (size_t)k < sizeof out) { memcpy(out + ol, nl, (size_t)k); ol += (size_t)k; } }
    f = fopen("/mnt/card/jellix/core_opts.cfg", "wb"); if (f) { fwrite(out, 1, ol, f); fclose(f); }
}
static void opt_change(int dir)
{
    const jx_option *o = g_o_get(g_osel); char vals[160], *tok[16], *p; int nt = 0, cur = 0, i;
    if (!o || !o->values) return;
    strncpy(vals, o->values, sizeof vals - 1); vals[sizeof vals - 1] = 0;
    for (p = vals; p && nt < 16; ) { tok[nt++] = p; p = strchr(p, '|'); if (p) *p++ = 0; }
    for (i = 0; i < nt; i++) if (o->current && !strcmp(tok[i], o->current)) cur = i;
    cur = (cur + dir + nt) % nt;
    if (g_o_set(o->key, tok[cur]) == 0) { opt_save(o->key, tok[cur]); }
}

/* ---- поля вокруг игры + счётчик FPS ---- */
static uint32_t g_shown = 0, g_hud_core = 0;
static uint16_t g_hud[56 * 26] __attribute__((aligned(8))); static int g_hud_ok = 0;
static void bars_paint(void)
{
    static uint16_t bar[40000] __attribute__((aligned(8))); static int bar_init = 0, bar_n = 0;
    int rx = g_ox + g_dw, by = g_oy + g_dh;
    if (!g_dc) return;
    if (!bar_init) { size_t i; for (i = 0; i < 40000; i++) bar[i] = 1; bar_init = 1; }
    if (g_barev > 1 && (bar_n++ % g_barev) != 0 && bar_n > 6) return;
    if (g_oy > 0 && (size_t)SW * (size_t)g_oy <= 40000u) gui_dc_draw_bitmap_ext(g_hal.dc, (unsigned char *)bar, 0, 0, SW, g_oy, 2);
    if (SH - by > 0 && (size_t)SW * (size_t)(SH - by) <= 40000u) gui_dc_draw_bitmap_ext(g_hal.dc, (unsigned char *)bar, 0, by, SW, SH - by, 2);
    if (g_ox > 0 && (size_t)g_ox * (size_t)g_dh <= 40000u) gui_dc_draw_bitmap_ext(g_hal.dc, (unsigned char *)bar, 0, g_oy, g_ox, g_dh, 2);
    if (SW - rx > 0 && (size_t)(SW - rx) * (size_t)g_dh <= 40000u) gui_dc_draw_bitmap_ext(g_hal.dc, (unsigned char *)bar, rx, g_oy, SW - rx, g_dh, 2);
}
static uint32_t g_pf_bars = 0, g_pf_hud = 0;
static void hud_pre_update(void)
{
    uint32_t tb0 = act_hal_now_ms(), tb1;
    if (g_hal_fbo_on) {
        if (g_hud_on && g_hud_ok && g_hal_cur_slot) { int yy; for (yy = 0; yy < 26; yy++) memcpy(g_hal_cur_slot + (size_t)yy * (size_t)g_hal_cur_slot_w + (size_t)(g_hal_cur_slot_w - 56), g_hud + (size_t)yy * 56u, 56u * 2u); }
        g_pf_hud += act_hal_now_ms() - tb0; return;
    }
    if (g_do_bars) bars_paint();
    tb1 = act_hal_now_ms(); g_pf_bars += tb1 - tb0;
    if (g_hud_on && g_hud_ok) gui_dc_draw_bitmap_ext(g_hal.dc, (unsigned char *)g_hud, SW - 56, 0, 56, 26, 2);
    g_pf_hud += act_hal_now_ms() - tb1;
}
static void hud_tick(uint32_t now)
{   /* раз в секунду: показано кадров/с, логических кадров/с, среднее время ядра на кадр */
    static uint32_t t0 = 0, f0 = 0, s0 = 0, c0 = 0; char l1[16], l2[16], l3[16]; act_canvas cv; unsigned dt, lf, sf, cm;
    if (!g_hud_on) return;
    if (!t0) { t0 = now; f0 = (uint32_t)g_frames; s0 = g_shown; c0 = g_hud_core; return; }
    if (now - t0 < 1000u) return;
    dt = now - t0; lf = ((uint32_t)g_frames - f0) * 1000u / dt; sf = (g_shown - s0) * 1000u / dt;
    cm = ((uint32_t)g_frames - f0) ? (unsigned)((g_hud_core - c0) / ((uint32_t)g_frames - f0)) : 0;
    t0 = now; f0 = (uint32_t)g_frames; s0 = g_shown; c0 = g_hud_core;
    snprintf(l1, sizeof l1, "SHOW %u", sf); snprintf(l2, sizeof l2, "LOGIC %u", lf); snprintf(l3, sizeof l3, "CORE %ums", cm);
    { size_t i; for (i = 0; i < 56 * 26; i++) g_hud[i] = 1; }
    cv.px = g_hud; cv.w = 56; cv.h = 26;
    act_cv_text(&cv, 1, 1, 1, ACT_RGB565(120, 255, 120), l1); act_cv_text(&cv, 1, 9, 1, ACT_RGB565(255, 255, 255), l2); act_cv_text(&cv, 1, 17, 1, ACT_RGB565(255, 220, 120), l3);
    g_hud_ok = 1;
}
/* have_frame=1: после нового кадра; 0: только перерисовать (пауза/меню/возврат фокуса). */
static void redraw(int have_frame)
{
    int ovl = g_pause || (g_msg[0] && act_hal_now_ms() < g_msg_until); uint32_t t0; const jx_fb *fb = NULL;
    (void)have_frame;
    if (g_run && g_api) fb = prepare_view(!(ovl || g_ovl_prev || g_fullpush));
    if (fb && g_hw_raw && (ovl || g_ovl_prev || g_fullpush)) fb = prepare_view(0);   /* для полного кадра (меню) нужен масштабированный буфер */
    t0 = act_hal_now_ms();
    if (ovl || g_ovl_prev || g_fullpush || !g_run || !fb) {  /* полный кадр: рамка + игра + меню */
        int y;
        memset(g_px, 0, sizeof g_px);
        if (fb) for (y = 0; y < g_dh; y++) memcpy(g_px + (size_t)(g_oy + y) * SW + g_ox, fb->px + (size_t)y * fb->stride, (size_t)g_dw * 2u);
        g_do_bars = 0; draw_overlay(); present();
        g_fullpush = 0;
    } else if (g_dc) {
        g_do_bars = 1;                                        /* поля красятся в hook перед gui_screen_update */
        if (g_hw_raw) { if (act_hal_video_present_hw(&g_hal, fb, g_ox, g_oy, g_dw, g_dh) != 0) { g_fullpush = 1; } }
        else act_hal_video_present(&g_hal, fb);                   /* только прямоугольник игры (по центру) */
    }
    g_ovl_prev = ovl; g_dirty = 0;
    g_pf_present += act_hal_now_ms() - t0; g_pf_pres_n++; g_shown++;
}

/* ---------- кадры ---------- */
static void quit_now(void) { sram_save(); L("quit requested"); g_quit = 1; g_run = 0; exit_msg_loop(); }

static uint32_t s_td0 = 0, s_tu0 = 0, s_tf0 = 0, s_tp0 = 0, s_ts0 = 0;
static void perf_report(uint32_t now)
{
    if (now - g_t_fps < 5000u || g_nlog >= 300) return;
    {
        static char pb[400]; static char pc[200]; int ck[5] = { 0, 0, 0, 0, 0 };
        act_hal_clk_get(&g_hal, ck);
        snprintf(pb, sizeof pb, "perf 5s: logic=%u shown=%u drop=%u core=%ums audio=%ums scale=%ums present=%ums idle=%ums maxfr=%ums ticks=%u view=%d %dx%d mode=%d clk=%d/%d/%d lvl=%d",
                 (unsigned)g_pf_n, (unsigned)g_pf_pres_n, (unsigned)g_pf_drop, (unsigned)g_pf_core, (unsigned)g_pf_audio, (unsigned)g_pf_scale,
                 (unsigned)g_pf_present, (unsigned)g_pf_idle, (unsigned)g_pf_maxfr, (unsigned)g_pf_ticks, g_view, g_dw, g_dh, g_mode, ck[0], ck[1], ck[2], ck[4]);
        snprintf(pc, sizeof pc, "perf2: fix=%u draw=%u pre=%u screen=%u bars=%u hud=%u aur=%u adr=%u", (unsigned)(g_hal_t_fix - s_tf0), (unsigned)(g_hal_t_draw - s_td0), (unsigned)(g_hal_t_pre - s_tp0), (unsigned)(g_hal_t_screen - s_ts0), (unsigned)g_pf_bars, (unsigned)g_pf_hud, (unsigned)g_hal_au_under, (unsigned)g_hal_au_drop);
        g_pf_bars = 0; g_pf_hud = 0;
        { static char pd[240]; snprintf(pd, sizeof pd, "perf3: rend=%u/%ums(max %u) skip=%u/%ums(max %u) amp=%u ablk=%u amin=%u agap=%ums(max %u)", (unsigned)g_pf_rn, (unsigned)g_pf_rms, (unsigned)g_pf_rmax, (unsigned)g_pf_sn, (unsigned)g_pf_sms, (unsigned)g_pf_smax, (unsigned)g_pf_amp, (unsigned)g_hal_au_blk, (unsigned)g_hal_au_mind, (unsigned)g_hal_au_gapms, (unsigned)g_hal_au_gapmax); g_hal_au_blk = 0; g_hal_au_mind = 99; g_hal_au_gapms = 0; g_hal_au_gapmax = 0; L(pb); L(pc); L(pd);
          { static char pe[160]; extern uint32_t g_hal_dt_sum, g_hal_dt_n, g_hal_dt_max, g_hal_dt_min, g_hal_sub_wait; snprintf(pe, sizeof pe, "perf4: ioctl n=%u avg=%ums min=%u max=%u | emu waits slot=%ums", (unsigned)g_hal_dt_n, g_hal_dt_n ? (unsigned)(g_hal_dt_sum / g_hal_dt_n) : 0u, (unsigned)(g_hal_dt_n ? g_hal_dt_min : 0u), (unsigned)g_hal_dt_max, (unsigned)g_hal_sub_wait); g_hal_dt_sum = g_hal_dt_n = g_hal_dt_max = g_hal_sub_wait = 0; g_hal_dt_min = 999; L(pe); } }
        Lf("frames total", (unsigned)g_frames); s_td0 = g_hal_t_draw; s_tu0 = g_hal_t_upd; s_tf0 = g_hal_t_fix; s_tp0 = g_hal_t_pre; s_ts0 = g_hal_t_screen;
    }
    g_pf_amp = 0; g_pf_rn = g_pf_rms = g_pf_sn = g_pf_sms = g_pf_rmax = g_pf_smax = 0; g_pf_core = g_pf_audio = g_pf_scale = g_pf_present = g_pf_n = g_pf_pres_n = g_pf_idle = g_pf_drop = g_pf_maxfr = g_pf_ticks = 0; g_t_fps = now;
}

/* Один шаг эмуляции по «часам реального времени»: сколько логических кадров должно быть выдано к этому моменту, столько и считаем
 * (до 4 за шаг; если отстали на 8+ кадров — сброс отсчёта). Вывод — один раз на шаг. Возвращает 1, если кадр выдан, иначе 0 и g_wait_ms. */
static int g_wait_ms = 0;
static int16_t g_abuf[8192]; static size_t g_abn = 0;
static void audio_post(int16_t *b, size_t pairs)
{   /* динамик один: смешать в моно, убавить (на максимуме он хрипит), мягко ограничить пики */
    static int ly = 0, ry = 0; size_t i;
    for (i = 0; i < pairs; i++) {
        int l = b[2 * i], r = b[2 * i + 1];
        if (g_alp > 0) { ly += ((l - ly) * (256 - g_alp)) >> 8; ry += ((r - ry) * (256 - g_alp)) >> 8; l = ly; r = ry; }
        if (g_amono) { l = r = (l + r) / 2; }
        l = l * g_again / 100; r = r * g_again / 100;
        if (l > 30000) l = 30000 + (l - 30000) / 8; if (l < -30000) l = -30000 + (l + 30000) / 8;
        if (r > 30000) r = 30000 + (r - 30000) / 8; if (r < -30000) r = -30000 + (r + 30000) / 8;
        if (l > 32767) l = 32767; if (l < -32768) l = -32768; if (r > 32767) r = 32767; if (r < -32768) r = -32768;
        b[2 * i] = (int16_t)l; b[2 * i + 1] = (int16_t)r;
    }
}

static int pace_skip(void)
{
    if (!g_pace) return 0;
    if (g_as_level <= 1) return (g_frames % 3) == 1;     /* 40 кадров/с: рисуем 2 из 3 (интервалы 2-1) */
    if (g_as_level == 2) return (int)(g_frames & 1u);    /* 30 */
    return (g_frames % 3) != 0;                          /* 20 */
}
static void as_apply(int level)
{
    char v[8]; if (g_pace) { g_as_level = level; return; }
    if (!g_o_set || !g_as_ik) return;
    if (g_as_fk) g_o_set(g_as_fk, "fixed_interval");
    snprintf(v, sizeof v, "%d", level); g_o_set(g_as_ik, v);
    g_as_level = level;
}
/* Автопропуск: раз в 30 логических кадров сравниваем реальное время с идеальным. Отстаём >8% — пропускаем больше кадров (ядро не рисует
 * пропущенные — это главная экономия, у SNES рисование ~половина времени кадра); запас >50% — пропускаем меньше. */
static void as_tick(uint32_t busy, int nframes)
{
    uint32_t now, dt, ideal;
    if (!g_as_on || !g_as_ik) return;
    g_as_busy += busy; g_as_wf += (uint32_t)nframes;
    if (!g_as_has) { g_as_w0 = act_hal_now_ms(); g_as_has = 1; g_as_wf = 0; g_as_busy = 0; return; }
    if (g_as_wf < 30) return;
    now = act_hal_now_ms(); dt = now - g_as_w0; ideal = g_as_wf * 1000u / (g_fps ? g_fps : 60u);
    if (g_as_hold > 0) g_as_hold--;
    else if (dt * 100u > ideal * 108u && g_as_level < g_as_max) { as_apply(g_as_level + 1); g_as_hold = 2; Lf("autoskip up", (unsigned)g_as_level); }
    else if (g_as_busy * 100u < dt * 50u && g_as_level > (g_pace ? 1 : 0)) { as_apply(g_as_level - 1); g_as_hold = 2; Lf("autoskip down", (unsigned)g_as_level); }
    g_as_w0 = now; g_as_wf = 0; g_as_busy = 0;
}

static int emu_step(void)
{
    uint32_t now = act_hal_now_ms(), due, target, per; int run, i; int32_t lag;
    if (g_resync) { g_t0 = now; g_prod = 0; g_resync = 0; g_pf_ticks = 0; }
    if (now - g_t0 > 1800000u) { uint32_t k = 1800u * g_fps; g_t0 += 1800000u; g_prod = g_prod > k ? g_prod - k : 0; }   /* раз в 30 мин сдвиг базы (нет переполнения) */
    due = (uint32_t)(((now - g_t0) * g_fps) / 1000u);
    lag = (int32_t)(due - g_prod);
    if (lag > 8) { g_pf_drop += (uint32_t)(lag - 1); g_prod = due - 1; lag = 1; }            /* долгая пауза/тормоз: не догоняем, а пропускаем */
    target = due + (uint32_t)g_ahead;
    run = (int)(target - g_prod);
    if (run <= 0) {
        int32_t k = (int32_t)g_prod + 1 - g_ahead; if (k < 0) k = 0;
        per = ((uint32_t)k * 1000u + g_fps - 1u) / g_fps;                                    /* когда придёт срок следующего кадра (мс от g_t0) */
        g_wait_ms = (int)(g_t0 + per) - (int)now; if (g_wait_ms < 0) g_wait_ms = 0;
        return 0;
    }
    if (run > 4) run = 4;
    {
        uint32_t tf = act_hal_now_ms(); int fresh_any = 0;
        for (i = 0; i < run; i++) {
            uint32_t t1 = act_hal_now_ms(), t2, t3; int sk;
            sk = pace_skip(); if (g_pace) g_skipfn(sk);
            g_api->run_frame(act_hal_input(&g_hal));
            t2 = act_hal_now_ms();
            { int f = g_fnew ? g_fnew() : 1; if (sk) f = 0; uint32_t d = t2 - t1; if (f) { fresh_any = 1; g_pf_rn++; g_pf_rms += d; if (d > g_pf_rmax) g_pf_rmax = d; } else { g_pf_sn++; g_pf_sms += d; if (d > g_pf_smax) g_pf_smax = d; } }
            { size_t an; while (g_abn + 600u * 2u <= sizeof g_abuf / sizeof g_abuf[0] && (an = g_api->audio(g_abuf + g_abn, 600)) > 0) { size_t q; for (q = 0; q < an * 2u; q++) { int v = g_abuf[g_abn + q]; if (v < 0) v = -v; if (v > g_pf_amp) g_pf_amp = (uint32_t)v; } g_abn += an * 2u; } }
            t3 = act_hal_now_ms();
            g_pf_core += t2 - t1; g_hud_core += t2 - t1; g_pf_audio += t3 - t2; g_prod++; g_frames++; g_pf_n++;
        }
        if (g_dirty) g_fullpush = 1;
        { int fresh = fresh_any;                          /* кадр пропущен ядром — не масштабируем и не выводим повторно */
          if (fresh || g_dirty || g_pause || (g_msg[0] && act_hal_now_ms() < g_msg_until)) redraw(1);
          as_tick(act_hal_now_ms() - tf, run); hud_tick(act_hal_now_ms()); }
        /* звук отдаём ПОСЛЕ вывода кадра: submit блокируется, пока в буфере нет места, и раньше это время стояло перед выводом */
        { uint32_t ta = act_hal_now_ms(); if (g_abn) { audio_post(g_abuf, g_abn / 2u); act_hal_audio_submit(&g_hal, g_abuf, g_abn / 2u); g_abn = 0; } g_pf_audio += act_hal_now_ms() - ta; }
        if (g_frames == run) L("first frame drawn");
        tf = act_hal_now_ms() - tf; if (tf > g_pf_maxfr) g_pf_maxfr = tf;
    }
    sram_autosave(act_hal_now_ms());
    perf_report(act_hal_now_ms());
    return 1;
}

/* режим 0: таймер GUI-потока. Внутри одного tick работаем в цикле и ждём usleep'ом, пока не придёт срок, чтобы не терять ~13 мс на каждый возврат в цикл сообщений. */
static int tick(void *p)
{
    uint32_t t_in; (void)p;
    if (!g_run) return 0;
    keydev_poll();
    t_in = act_hal_now_ms(); g_pf_ticks++;
    if (g_pause) { if (g_dirty && (g_mode == 0 || g_thr_ack)) redraw(0); g_resync = 1; return 0; }
    if (g_mode == 1) {                                     /* режим 1: кадры считает поток; здесь — только флаг «успешного запуска» */
        if (g_frames > 300 && g_flag_set) { remove(MODE1_FLAG); g_flag_set = 0; L("mode1 flag cleared (thread ok)"); }
        return 0;
    }
    for (;;) {
        uint32_t now;
        if (emu_step() == 0) {
            if (g_wait_ms >= 1 && g_wait_ms <= 8 && (int)(act_hal_now_ms() - t_in) + g_wait_ms < g_slice) { usleep((useconds_t)g_wait_ms * 1000u); g_pf_idle += (uint32_t)g_wait_ms; continue; }
            break;
        }
        now = act_hal_now_ms();
        if ((int)(now - t_in) >= g_slice) break;
    }
    return 0;
}

/* режим 1: поток эмуляции. Меню паузы рисует GUI-поток только после подтверждения (g_thr_ack), пока ядро стоит. */
static void *emu_thread(void *arg)
{
    (void)arg; L("emu thread started");
    while (!g_quit) {
        if (g_pause || !g_run) { g_thr_ack = 1; usleep(15000); g_resync = 1; continue; }
        g_thr_ack = 0;
        if (emu_step() == 0) {
            int w = g_wait_ms; if (w < 1) w = 1; if (w > 10) w = 10;
            usleep((useconds_t)w * 1000u); g_pf_idle += (uint32_t)w;
        } else {
            usleep(1000);                                  /* уступить процессор GUI-потоку (кнопки/сообщения), даже если эмуляция не успевает */
            g_pf_idle += 1u;
        }
    }
    g_thr_done = 1; L("emu thread ended"); return NULL;
}

static void on_key(uint32_t val, uint32_t type)
{
    uint16_t edge;
    if (g_kd_active && !g_kd_inject && (type == 0x20000000u || type == 0x04000000u || type == 0x01000000u) && (val & 0x3fffu)) return;  /* клавиши уже идут из /dev/key */
    edge = act_hal_key_event(&g_hal, val, type);
    {   /* отдельный журнал клавиш (не ограничен общим лимитом лога): нужен, чтобы увидеть, как приходят две кнопки сразу */
        static int nk = 0;
        if (nk < 300 && !(val == 0 && type == 0)) {
            FILE *kf = fopen("/mnt/card/jellix/key_log.txt", nk ? "ab" : "wb");
            if (kf) { { char kb[96]; snprintf(kb, sizeof kb, "[%u] val=0x%x type=0x%x held=0x%x\n", (unsigned)act_hal_now_ms(), (unsigned)val, (unsigned)type, (unsigned)act_hal_input(&g_hal)); fwrite(kb, 1, strlen(kb), kf); } fclose(kf); nk++; }
        }
    }
    if (!g_run) { if (edge & (JX_BIT(JX_B) | JX_BIT(JX_A))) { L("exit from error screen"); exit_msg_loop(); } return; }
    /* Пауза: START+SELECT вместе, либо поочерёдно в пределах 1,2 с (железо часто присылает кнопки по одной), либо долгое SELECT */
    {
        static uint32_t t_st = 0, t_se = 0; uint32_t now = act_hal_now_ms(); int go = 0;
        if (type == 0x20000000u && val == 0x8u) t_st = now ? now : 1u;
        if (type == 0x20000000u && val == 0x4u) t_se = now ? now : 1u;
        if (t_st && t_se && (uint32_t)(now - t_st) < 1200u && (uint32_t)(now - t_se) < 1200u) go = 1;
        if (type == 0x10000000u && val == 0x4u) go = 1;
        if ((act_hal_input(&g_hal) & (JX_BIT(JX_START) | JX_BIT(JX_SELECT))) == (JX_BIT(JX_START) | JX_BIT(JX_SELECT))) go = 1;
        if (!g_pause && go) { t_st = t_se = 0; g_pause = 1; g_sel = 0; g_menu = 0; g_dirty = 1; sram_save(); L("pause menu"); return; }
    }
    if (!g_pause) return;
    if (g_mode == 1 && !g_thr_ack) return;                /* ядро ещё не остановилось — меню пока не трогаем */
    if (g_menu == 1) {
        int cnt = g_o_count ? g_o_count() : 0;
        if (cnt <= 0) { g_menu = 0; g_dirty = 1; return; }
        if (edge & JX_BIT(JX_UP)) { g_osel = (g_osel + cnt - 1) % cnt; g_dirty = 1; }
        if (edge & JX_BIT(JX_DOWN)) { g_osel = (g_osel + 1) % cnt; g_dirty = 1; }
        if (g_osel < g_oscroll) g_oscroll = g_osel; if (g_osel > g_oscroll + 6) g_oscroll = g_osel - 6;
        if (edge & JX_BIT(JX_LEFT)) { opt_change(-1); g_dirty = 1; }
        if (edge & (JX_BIT(JX_RIGHT) | JX_BIT(JX_A))) { opt_change(1); g_dirty = 1; }
        if (edge & JX_BIT(JX_B)) { g_menu = 0; g_dirty = 1; }
        return;
    }
    {
        int acts[8], n = menu_acts(acts), act;
        if (g_sel >= n) g_sel = 0;
        act = acts[g_sel];
        if (edge & JX_BIT(JX_UP)) { g_sel = (g_sel + n - 1) % n; g_dirty = 1; }
        if (edge & JX_BIT(JX_DOWN)) { g_sel = (g_sel + 1) % n; g_dirty = 1; }
        if (edge & JX_BIT(JX_B)) { g_pause = 0; g_dirty = 1; }
        if (act == MA_VIEW && (edge & (JX_BIT(JX_LEFT) | JX_BIT(JX_RIGHT) | JX_BIT(JX_A)))) {
            g_view = (g_view + ((edge & JX_BIT(JX_LEFT)) ? 2 : 1)) % 3; kv_save("/mnt/card/jellix/settings.cfg", "game_view", g_view); g_dirty = 1; g_fullpush = 1;
        } else if (act == MA_GAIN && (edge & (JX_BIT(JX_LEFT) | JX_BIT(JX_RIGHT) | JX_BIT(JX_A)))) {
            static const int GS[] = { 20, 30, 40, 50, 60, 70, 80, 100 }; int gi = 0, k;
            for (k = 0; k < 8; k++) if (GS[k] <= g_again) gi = k;
            gi = (gi + ((edge & JX_BIT(JX_LEFT)) ? 7 : 1)) % 8; g_again = GS[gi]; kv_save("/mnt/card/jellix/emu.cfg", "audio_gain", g_again); g_dirty = 1;
        } else if (edge & JX_BIT(JX_A)) {
            g_dirty = 1;
            if (act == MA_CONT) g_pause = 0;
            else if (act == MA_SAVE) state_op(1);
            else if (act == MA_LOAD) { state_op(0); g_pause = 0; }
            else if (act == MA_CORE) { g_menu = 1; g_osel = 0; g_oscroll = 0; }
            else if (act == MA_EXIT) quit_now();
        }
    }
}

static void win_cb(gui_wm_message_t *pmsg)
{
    switch (pmsg->msgid)
    {
    case WM_MSG_CREATE: break;
    case WM_MSG_KEY: {
        key_event_t *k = (key_event_t *)(pmsg->data.p);
        on_key((uint32_t)k->val, (uint32_t)k->type);
        clear_key_msg_queue(-1, KEY_TYPE_HOLD);   /* только повторы HOLD: раньше чистилась ВСЯ очередь и терялась вторая одновременная кнопка */
        break; }
    default: gui_wm_default_callback(pmsg); break;
    }
}


/* ---- v1.15: чтение /dev/key напрямую (как стоковый SDK-хост game_emu.app: open("/dev/key",2); read(fd,&v,4)).
   Сервер клавиш msg_serv отдаёт по ОДНОЙ клавише (VERIFIED key_log v1.14), поэтому две кнопки сразу не работали.
   Формат значения — GUESS: маска тех же одиночных битов (0x10 UP ... 0x2000 X). Значения вне 0x3fff считаются мусором. ---- */
#define KD_KNOWN 0x3fffu
static volatile uint32_t g_kd_raw = 0, g_kd_ok = 0, g_kd_bad = 0, g_kd_reads = 0;
           /* 1 после первого допустимого ненулевого значения */
static uint32_t g_kd_prev = 0;
static void kd_log(const char *s) { FILE *f = fopen("/mnt/card/jellix/key_log.txt", "ab"); if (f) { fwrite(s, 1, strlen(s), f); fclose(f); } }
static void *keydev_thread(void *arg)
{
    int fd, n, rcm; uint32_t rec[3], last = 0xffffffffu, nlog = 0, nn = 0; char b[160]; (void)arg;
    fd = open("/dev/key", 2);
    snprintf(b, sizeof b, "dev open fd=%d\n", fd); kd_log(b);
    if (fd < 0) return NULL;
    rcm = ioctl(fd, 0x4003, 1UL);            /* режим 1: записи по 12 байт {type, key_word (битовая маска кнопок), joystick} — VERIFIED на приставке (knopki_test) */
    snprintf(b, sizeof b, "dev mode1 rc=%d\n", rcm); kd_log(b);
    while (!g_quit) {
        rec[0] = rec[1] = rec[2] = 0;
        n = (int)read(fd, rec, 12);
        if (nn < 8 || (n != 4 && n != 12 && nn < 40)) { snprintf(b, sizeof b, "dev read n=%d w=%x,%x,%x\n", n, (unsigned)rec[0], (unsigned)rec[1], (unsigned)rec[2]); kd_log(b); nn++; }
        if (n == 12) { rec[0] = rec[1]; n = 4; }   /* key_word — маска; несколько бит = несколько кнопок сразу */
        if (n != 4) { usleep(4000); continue; }
        g_kd_reads++;
        if (nlog < 60 && rec[0] != last) { snprintf(b, sizeof b, "[%u] dev key=0x%x\n", (unsigned)act_hal_now_ms(), (unsigned)rec[0]); kd_log(b); nlog++; }
        last = rec[0];
        if (rec[0] & ~KD_KNOWN) g_kd_bad++;
        g_kd_raw = rec[0] & KD_KNOWN; g_kd_ok = 1; g_kd_active = 1;
        usleep(2000);
    }
    ioctl(fd, 0x4003, 0UL);                  /* как штатный libemu при выходе */
    close(fd); return NULL;
}
static void keydev_poll(void)
{
    uint32_t cur, ch, bit;
    if (!g_kd_active) return;
    cur = g_kd_raw; ch = cur ^ g_kd_prev;
    if (!ch) return;
    for (bit = 1u; bit & KD_KNOWN; bit <<= 1)
        if (ch & bit) { g_kd_inject = 1; on_key(bit, (cur & bit) ? 0x20000000u : 0x04000000u); g_kd_inject = 0; }
    g_kd_prev = cur;
}

static int sys_proc(msg_apps_t *msg)
{
    msg_reply_t t;
    memset(&t, 0, sizeof t);
    switch ((int)msg->type)
    {
    case MSG_SET_APP_FOREGROUND_SYNC: t.type = MSG_REPLY_SUCCESS; reply_sync_msg(&t); if (g_win) gui_wm_set_focus(g_win); g_dirty = 1; break;
    case MSG_SET_APP_FOREGROUND: if (g_win) gui_wm_set_focus(g_win); g_dirty = 1; break;
    case MSG_SET_APP_BACKGROUND_SYNC: case MSG_SET_APP_BACKGROUND: t.type = MSG_REPLY_SUCCESS; reply_sync_msg(&t); break;
    case MSG_ACTIVE_SYNC: t.type = MSG_REPLY_SUCCESS; reply_sync_msg(&t); g_dirty = 1; break;
    case MSG_APP_QUIT: L("MSG_APP_QUIT"); sram_save(); g_run = 0; exit_msg_loop(); break;
    default: Lf("msg", (unsigned)msg->type); break;
    }
    return 0;
}

static void fail_screen(const char *l1, const char *l2)
{
    act_canvas cv; cv.px = g_px; cv.w = SW; cv.h = SH;
    memset(g_px, 0, sizeof g_px);
    draw_text_c(&cv, 240, 110, 3, ACT_RGB565(255, 120, 100), l1);
    draw_text_c(&cv, 240, 160, 2, ACT_RGB565(220, 220, 220), l2);
    present();
}

static int g_cpu_idx, g_key_raw; static unsigned g_clk_mn, g_clk_mx;
int main(int argc, const char *argv[])
{
    msg_apps_t m2; int i; char b[260]; const char *core = NULL, *rom = NULL; const jx_core_info *inf; size_t mem_n;
    L("=== jellix emulator start === v" JLXE_VERSION);
    for (i = 0; i < argc && i < 8; i++) { snprintf(b, sizeof b, "argv[%d]=%s", i, argv[i]); L(b); }
    for (i = 1; i + 1 < argc; i++) {
        if (!strcmp(argv[i], "--core")) core = argv[i + 1];
        else if (!strcmp(argv[i], "--rom")) rom = argv[i + 1];
    }
    if (!act_lib_init(NULL)) { L("lib init failed"); act_lib_deinit(); return 0; }
    Lf("applib_init", (unsigned)applib_init(argc, argv, APP_TYPE_GUI));
    g_win = gui_wm_create_window(0, 0, SW, SH, WM_CREATE_SHOW, win_cb, 0);
    Lf("window", (unsigned)g_win);
    if (g_win != 0) { gui_wm_set_focus(g_win); g_dc = gui_dc_get((unsigned short)g_win); }
    g_hal_log_hook = L;
    act_hal_init(&g_hal, g_win, g_dc, SW, SH);
    opaque_apply();
    act_hal_load_keymap(&g_hal);
    {   /* настройки лаунчера: cpu=0/1/2, key_raw=0/1 */
        char sb[600]; FILE *sf = fopen("/mnt/card/jellix/settings.cfg", "rb"); int cpu = 1, raw = 1; size_t sn = 0;
        if (sf) { sn = fread(sb, 1, sizeof sb - 1, sf); fclose(sf); }
        sb[sn] = 0;
        { char *q = strstr(sb, "\ncpu="); if (q) cpu = atoi(q + 5); q = strstr(sb, "\nkey_raw="); if (q) raw = atoi(q + 9); q = strstr(sb, "\ngame_view="); if (q) g_view = atoi(q + 11); if (g_view < 0 || g_view > 4) g_view = 0; }
        g_cpu_idx = cpu; g_key_raw = raw;
        load_emu_cfg();
        if (cfg_view >= 0 && cfg_view <= 4) g_view = cfg_view;
        if (g_fbout) {
            int fr = act_hal_fbo_open(&g_hal);
            Lf(fr == 0 ? "fbout: /dev/fb вывод включён" : "fbout: ОШИБКА, игра не запущена, код", (unsigned)(-fr));
            if (fr != 0) {   /* GUI-вывод медленный и не нужен: показываем ошибку и выходим */
                act_canvas ec; char em[48]; ec.px = g_px; ec.w = SW; ec.h = SH; memset(g_px, 0, sizeof g_px);
                snprintf(em, sizeof em, "ОШИБКА /dev/fb: код %d", -fr);
                act_cv_text(&ec, 40, 120, 2, ACT_RGB565(255, 90, 90), em);
                act_cv_text(&ec, 40, 150, 1, ACT_RGB565(255, 255, 255), "Выключите питанием на 6 с и запустите снова");
                present(); usleep(4000000);
                if (g_win) gui_wm_delete_window(g_win);
                act_hal_shutdown(&g_hal); applib_quit(); act_lib_deinit(); return 0;
            }
        }
        if (raw) Lf("raw keys rc", (unsigned)act_hal_raw_keys(&g_hal, 1));
        if (cpu > 0 || cfg_clk_min > 0) {
            unsigned mn = cpu >= 2 ? 27u : 24u, mx = 27u;
            if (cfg_clk_min > 0) mn = (unsigned)cfg_clk_min;
            if (cfg_clk_max > 0) mx = (unsigned)cfg_clk_max;
            Lf("clk set rc", (unsigned)act_hal_clk_set(&g_hal, mn, mx)); g_clk_mn = mn; g_clk_mx = mx; g_cpu_idx = 1;
            { int ck[5] = { 0, 0, 0, 0, 0 }; char kb[120]; act_hal_clk_get(&g_hal, ck); snprintf(kb, sizeof kb, "clk after set: corepll=%d cclk=%d sclk=%d pclk=%d level=%d", ck[0], ck[1], ck[2], ck[3], ck[4]); L(kb); }
        }
        if (cfg_ddr) ddr_boost(1);
    }
    register_sys_dispatcher((sys_msg_proc)sys_proc);
    fail_screen("LOADING", "JELLIX EMULATOR");
    L("screen up");
    if (cfg_membench) membench();
    if (!core || !rom) { L("no --core/--rom"); fail_screen("NO GAME", "BAD ARGUMENTS"); goto loop; }
    snprintf(g_romp, sizeof g_romp, "%s", rom); base_name(rom, g_name, sizeof g_name);
    L(g_romp);
    g_rom = read_big(rom, &g_rom_n, &g_rom_sys);
    Lf("rom bytes", (unsigned)g_rom_n); Lf("rom via sys_mem", (unsigned)g_rom_sys);
    if (!g_rom) { fail_screen("ROM READ ERROR", g_name); goto loop; }
    g_dso = dlopen(core, RTLD_NOW);
    snprintf(b, sizeof b, "dlopen %s -> 0x%x", core, (unsigned)(unsigned long)g_dso); L(b);
    if (!g_dso) { fail_screen("CORE LOAD ERROR", "CHECK jellix/cores"); goto loop; }
    {
        const jx_core_api *(*getapi)(void) = (const jx_core_api *(*)(void))dlsym(g_dso, "jx_core_get_api");
        Lf("dlsym get_api", (unsigned)(unsigned long)getapi);
        if (!getapi) { fail_screen("BAD CORE", "NO jx_core_get_api"); goto loop; }
        g_api = getapi();
        Lf("api ptr", (unsigned)(unsigned long)g_api);
    }
    if (!g_api || g_api->api_version != JX_CORE_API_VERSION) { Lf("api version", g_api ? g_api->api_version : 0); fail_screen("BAD CORE", "API VERSION"); g_api = NULL; goto loop; }
    { const char *sl = strrchr(core, '/'); char *dt; snprintf(g_corebase, sizeof g_corebase, "%s", sl ? sl + 1 : core); dt = strrchr(g_corebase, '.'); if (dt) *dt = 0; }
    g_o_count = (int (*)(void))dlsym(g_dso, "jx_core_option_count");
    g_o_get = (const jx_option *(*)(int))dlsym(g_dso, "jx_core_option_get");
    g_o_set = (int (*)(const char *, const char *))dlsym(g_dso, "jx_core_option_set");
    g_s_size = (size_t (*)(void))dlsym(g_dso, "jx_core_sram_size");
    g_s_data = (void *(*)(void))dlsym(g_dso, "jx_core_sram_data");
    if (!g_o_count || !g_o_get) g_o_count = NULL;
    g_sram_get = (int (*)(uint8_t **, size_t *))dlsym(g_dso, "jx_core_gb_sram");
    g_sram_put = (int (*)(const uint8_t *, size_t))dlsym(g_dso, "jx_core_gb_load_sram");
    inf = g_api->info();
    snprintf(b, sizeof b, "core %s %dx%d fps=%d mem=%u", inf->name, inf->max_w, inf->max_h, inf->fps, (unsigned)inf->mem_needed); L(b);
    mem_n = inf->mem_needed + 64u; g_mem = big_alloc(mem_n, &g_mem_sys);
    g_mem_nn = mem_n;
    if (g_mem && g_mem_sys == 2) g_mem = cacheify(g_mem, mem_n);
    Lf("mem alloc", (unsigned)(unsigned long)g_mem); Lf("mem via sys_mem", (unsigned)g_mem_sys);
    if (!g_mem) { fail_screen("OUT OF MEMORY", ""); g_api = NULL; goto loop; }
    { static jx_core_env env; env.log = core_log;
      Lf("init rc", (unsigned)g_api->init(&env, g_mem, mem_n)); }
    apply_core_opts();
    g_fnew = (int (*)(void))dlsym(g_dso, "jx_core_frame_new");
    if (!strcmp(g_corebase, "snes")) { g_as_fk = "snes9x2002_frameskip"; g_as_ik = "snes9x2002_frameskip_interval"; }
    else if (!strcmp(g_corebase, "nes_qn")) { g_as_fk = NULL; g_as_ik = "frameskip"; }
    else if (!strcmp(g_corebase, "md")) { g_as_fk = NULL; g_as_ik = "frameskip"; if (g_as_max > 2) g_as_max = 2; }
    else g_as_ik = NULL;
    if (g_as_on && g_as_ik && g_o_set) { as_apply(0); Lf("autoskip on, max", (unsigned)g_as_max); Lf("frame_new export", (unsigned)(g_fnew != NULL)); }
    g_skipfn = (void (*)(int))dlsym(g_dso, "jx_core_skip_next");
    if (g_skipfn && g_pace_cfg && g_as_on && g_as_ik) { g_pace = 1; g_as_level = 1; g_as_max = 3; L("pace40: manual frame skip on (render 2 of 3)"); } else L("pace40: off");
    g_hal_pre_update = hud_pre_update; Lf("bars every", (unsigned)g_barev); Lf("fps hud", (unsigned)g_hud_on);
    i = g_api->load(g_rom, g_rom_n, g_romp);
    Lf("load rc", (unsigned)i);
    inf = g_api->info();                                    /* после load() fps/частота могут измениться (md: PAL, sound_rate) */
    { char ib[120]; snprintf(ib, sizeof ib, "info after load: fps=%d rate=%u", inf->fps, (unsigned)inf->audio_rate); L(ib); }
    if (i != 0) { fail_screen("GAME NOT SUPPORTED", g_name); g_api = NULL; goto loop; }
    sram_load();
    if (inf->audio_rate > 0) {
        int arc = act_hal_audio_open(&g_hal, (int)inf->audio_rate, 2);
        Lf("audio open rc", (unsigned)arc);
    }
    if (inf->fps > 0) { g_period = 1000000u / (uint32_t)inf->fps; g_fps = inf->fps; }
    if (g_mode == 1 && g_ahead > 0) g_ahead = 0;
    g_last = act_hal_now_ms(); g_t_fps = g_last; g_sram_last_ms = g_last; g_resync = 1; g_run = 1;
    if (g_mode == 1) {                                      /* автооткат: если прошлый запуск потокового режима не дошёл до «флага успеха» — сбой/зависание → режим 0 */
        FILE *ff = fopen(MODE1_FLAG, "rb");
        if (ff) { fclose(ff); remove(MODE1_FLAG); g_mode = 0; g_ahead = 1; L("mode1 flag found: previous thread run did not finish cleanly -> TIMER MODE this time only (flag removed, next launch retries thread mode)"); }
        else { ff = fopen(MODE1_FLAG, "wb"); if (ff) { fwrite("1", 1, 1, ff); fclose(ff); g_flag_set = 1; } }
    }
    if (g_keydev_on) {
        pthread_attr_t ka; pthread_t kt; int kr;
        pthread_attr_init(&ka); ka.stacksize = 16 * 1024;
        { int rks = act_hal_key_server(&g_hal, 0); Lf("key server off rc", (unsigned)rks); g_ks_off = (rks == 0); }   /* как штатный эмулятор: msg_serv отдаёт только по одной кнопке */
        kr = pthread_create(&kt, &ka, keydev_thread, NULL); Lf("keydev thread rc", (unsigned)kr);
    }
    if (g_mode == 1) {
        pthread_attr_t attr; int prc;
        pthread_attr_init(&attr); attr.stacksize = 64 * 1024;
        prc = pthread_create(&g_tid, &attr, emu_thread, NULL);
        Lf("pthread_create rc", (unsigned)prc); if (prc == 0) g_thr_started = 1;
        if (prc != 0) { g_mode = 0; g_ahead = 1; L("thread failed -> timer mode"); if (g_flag_set) { remove(MODE1_FLAG); g_flag_set = 0; } }
    }
    g_tm = set_timer(g_mode == 1 ? 30 : 10, tick, NULL);
    Lf("timer", (unsigned)g_tm);
    L("running");
loop:
    L("message loop");
    while (get_msg(&m2) == true) dispatch_msg(&m2);
    L("loop ended");
    g_quit = 1;
    if (g_ks_off) { usleep(20000); Lf("key server on rc", (unsigned)act_hal_key_server(&g_hal, 1)); g_ks_off = 0; }
    if (g_thr_started) { int w; for (w = 0; w < 150 && !g_thr_done; w++) usleep(10000); if (!g_thr_done) L("emu thread did not stop");   /* pthread_join (7,100) нет в проверенной таблице — не используем */ }
    unregister_sys_dispatcher();
    if (g_tm >= 0) kill_timer(g_tm);
    if (g_api) sram_save();
    if (g_flag_set) { remove(MODE1_FLAG); g_flag_set = 0; }
    ddr_boost(0);
    if (g_cpu_idx > 0) act_hal_clk_clear(&g_hal, g_clk_mn, g_clk_mx);
    if (g_key_raw) act_hal_raw_keys(&g_hal, 0);
    if (g_api) { g_api->unload(); }
    if (g_dso) dlclose(g_dso);
    cache_release_all();
    if (g_hal_fbo_on) act_hal_fbo_close(&g_hal);
    opaque_restore();
    if (g_win) gui_wm_delete_window(g_win);
    act_hal_shutdown(&g_hal);
    applib_quit();
    act_lib_deinit();
    L("=== jellix emulator end ===");
    return 0;
}
