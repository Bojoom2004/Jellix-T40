/* jlxperf.app — «Тест скорости Jellix». Имитирует игру: «ядро» (нагрузка X мс на кадр) -> масштабирование -> вывод кадра -> звук, 60 кадров/с.
 * Показывает, сколько кадров игры реально успевает (ЛОГИКА) и сколько выводится (ПОКАЗ), и сколько мс уходит на масштаб/вывод/звук.
 * Так видно, какой способ вывода быстрее. A — запуск одного теста (4 с) с текущими настройками; START — автотест (набор режимов); B — выход.
 * Результаты также пишутся в /mnt/card/jellix/perf_log.txt. */
#ifdef JX_TARGET_ACT
#include "jlxt_common.h"
#include <pthread.h>

extern int g_ao_p32, g_ao_p33, g_ao_ring;

typedef struct { int mode, push, every, load, audio, fix; } pcfg;
static pcfg g_c = { 2, 1, 1, 0, 0, 1 };
static const int LOADS[4] = { 0, 8, 16, 24 };
static const char *const MODE_NAME[5] = { "1:1 240x160", "X2 240x160", "ВЫСОТА 256x240", "ВЫСОТА 256x224", "1:1 256x240" };
static const int SRC_W[5] = { 240, 240, 256, 256, 256 }, SRC_H[5] = { 160, 160, 240, 224, 240 };
static const int DST_W[5] = { 240, 480, 341, 366, 256 }, DST_H[5] = { 160, 320, 320, 320, 240 };
#define RUN_MS 4000u

static volatile int g_busy = 0, g_row = 0, g_dirty = 1, g_suite = 0, g_stop = 0, g_cur = 0, g_total = 0;
typedef struct { pcfg c; uint32_t logic, shown, ms, t_gen, t_scale, t_pres, t_aud, aud_max, t_draw, t_upd; } res_t;
#define MAXR 24
static res_t g_res[MAXR]; static volatile int g_nres = 0;

static uint16_t g_src[256 * 240] __attribute__((aligned(32)));
static uint16_t g_dst[480 * 320] __attribute__((aligned(32)));
static int16_t g_chunk[1600 * 2];
static int16_t g_xmap[512];

static void make_src(int w, int h)
{
    int x, y;
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) {
        uint16_t c;
        if (x < 8 || x >= w - 8 || y < 4 || y >= h - 4) c = 0;                        /* чёрные края, как в играх (пиксель 0x0000) */
        else c = ACT_RGB565((x * 255) / w, (y * 255) / h, 128 + ((x ^ y) & 31) * 3);
        g_src[y * w + x] = c;
    }
}
static void animate(int w, int h, int n)
{
    int bx = 20 + (n * 3) % (w - 70), by = 20 + (n * 2) % (h - 70), x, y;
    for (y = 0; y < 32; y++) for (x = 0; x < 32; x++) g_src[(by + y) * w + bx + x] = (uint16_t)(0xFFFF - (uint16_t)(n << 3));
}
static void burn(uint32_t ms)
{
    uint32_t t = act_hal_now_ms(); volatile uint32_t s = 0;
    while ((int)(act_hal_now_ms() - t) < (int)ms) { int i; for (i = 0; i < 2000; i++) s += (uint32_t)i; }
}
/* масштаб «ближайший» в g_dst (размер dw x dh) */
static void scale_nn(int sw, int sh, int dw, int dh)
{
    int x, y, sy = 0, acc = 0;
    if (dw == sw * 2 && dh == sh * 2) {
        for (y = 0; y < sh; y++) {
            uint32_t *d0 = (uint32_t *)(void *)(g_dst + (size_t)(2 * y) * dw), *d1 = (uint32_t *)(void *)(g_dst + (size_t)(2 * y + 1) * dw);
            const uint16_t *s = g_src + (size_t)y * sw;
            for (x = 0; x < sw; x++) { uint32_t p = s[x]; p |= p << 16; d0[x] = p; d1[x] = p; }
        }
        return;
    }
    for (x = 0; x < dw; x++) g_xmap[x] = (int16_t)((x * sw) / dw);
    for (y = 0; y < dh; y++) {
        const uint16_t *s = g_src + (size_t)sy * sw; uint16_t *d = g_dst + (size_t)y * dw;
        for (x = 0; x < dw; x++) d[x] = s[g_xmap[x]];
        acc += sh; while (acc >= dh) { acc -= dh; sy++; }
        if (sy >= sh) sy = sh - 1;
    }
}

static void run_one(const pcfg *c, res_t *r)
{
    int m = c->mode, sw = SRC_W[m], sh = SRC_H[m], dw = DST_W[m], dh = DST_H[m], n = 0, opened = 0;
    uint32_t t0, now, tend; jx_fb fbrect, fbfull;
    memset(r, 0, sizeof *r); r->c = *c;
    make_src(sw, sh);
    g_hal.view_mode = 0;
    g_hal_fix_black = c->fix;
    fbrect.px = g_dst; fbrect.w = dw; fbrect.h = dh; fbrect.stride = dw;
    fbfull = g_fb;
    if (c->audio) { g_ao_p32 = 0x200; g_ao_p33 = 8; g_ao_ring = 1; g_hal.audio_calls = 0; g_hal.audio_ms_max = 0; opened = (act_hal_audio_open(&g_hal, 44100, 2) == 0); }
    g_hal_t_draw = 0; g_hal_t_upd = 0;
    t0 = act_hal_now_ms(); tend = t0 + RUN_MS;
    for (;;) {
        uint32_t due = t0 + (uint32_t)(n * 50) / 3u, a, b;
        now = act_hal_now_ms();
        if (now >= tend || g_stop) break;
        if ((int)(due - now) > 0) { usleep((uint32_t)(due - now) * 1000u); }
        else if ((int)(now - due) > 100) { t0 = now - (uint32_t)(n * 50) / 3u + 17u; }   /* отстали больше чем на 6 кадров — не копить долг */
        a = act_hal_now_ms();
        animate(sw, sh, n); if (c->load) burn((uint32_t)c->load);
        b = act_hal_now_ms(); r->t_gen += b - a; r->logic++;
        if (c->audio && opened) {
            int cnt = 44100 / 60, i; uint32_t a2 = act_hal_now_ms();
            for (i = 0; i < cnt; i++) { int16_t v = (int16_t)((((n * cnt + i) / 50) & 1) ? 2500 : -2500); g_chunk[2 * i] = v; g_chunk[2 * i + 1] = v; }
            act_hal_audio_submit(&g_hal, g_chunk, (size_t)cnt); r->t_aud += act_hal_now_ms() - a2;
        }
        if ((n % c->every) == 0) {
            const uint16_t *src = g_src; int ex = (m == 0 || m == 4);
            a = act_hal_now_ms();
            if (!ex) { scale_nn(sw, sh, dw, dh); src = g_dst; }
            b = act_hal_now_ms(); r->t_scale += b - a;
            a = b;
            if (c->push == 0) {                                   /* весь экран 480x320: рамка + кадр */
                int y, ox = (TW - dw) / 2, oy = (TH - dh) / 2;
                { uint32_t *p = (uint32_t *)(void *)g_px; int k; for (k = 0; k < TW * TH / 2; k++) p[k] = 0x00010001u; }
                for (y = 0; y < dh; y++) memcpy(g_px + (size_t)(oy + y) * TW + ox, src + (size_t)y * dw, (size_t)dw * 2u);
                act_hal_video_present(&g_hal, &fbfull);
            } else {                                              /* только прямоугольник игры */
                fbrect.px = (uint16_t *)(void *)src; act_hal_video_present(&g_hal, &fbrect);
            }
            r->t_pres += act_hal_now_ms() - a; r->shown++;
        }
        n++;
    }
    r->ms = act_hal_now_ms() - t0; r->t_draw = g_hal_t_draw; r->t_upd = g_hal_t_upd;
    if (c->audio) { r->aud_max = g_hal.audio_ms_max; if (opened) act_hal_audio_close(&g_hal); }
    g_hal_fix_black = 1;
}
static void log_res(int i, const res_t *r)
{
    char b[220]; uint32_t ms = r->ms ? r->ms : 1u;
    snprintf(b, sizeof b, "#%d mode=%s push=%s every=%d load=%d audio=%d fix=%d | logic=%u (%u fps) shown=%u (%u fps) | per-frame ms: gen=%u scale=%u present=%u (draw=%u update=%u) audio=%u audmax=%u",
             i, MODE_NAME[r->c.mode], r->c.push ? "rect" : "full", r->c.every, LOADS[r->c.load], r->c.audio, r->c.fix,
             (unsigned)r->logic, (unsigned)(r->logic * 1000u / ms), (unsigned)r->shown, (unsigned)(r->shown * 1000u / ms),
             (unsigned)(r->logic ? r->t_gen / r->logic : 0), (unsigned)(r->shown ? r->t_scale / r->shown : 0), (unsigned)(r->shown ? r->t_pres / r->shown : 0), (unsigned)(r->shown ? r->t_draw / r->shown : 0), (unsigned)(r->shown ? r->t_upd / r->shown : 0),
             (unsigned)(r->logic ? r->t_aud / r->logic : 0), (unsigned)r->aud_max);
    { FILE *f = fopen("/mnt/card/jellix/perf_log.txt", "ab"); if (f) { fwrite(b, 1, strlen(b), f); fwrite("\n", 1, 1, f); fclose(f); } }
}
/* набор режимов автотеста: mode push every load audio fix */
static const pcfg SUITE[] = {
    { 2, 0, 1, 0, 0, 1 }, { 2, 1, 1, 0, 0, 1 }, { 2, 1, 1, 0, 0, 0 }, { 0, 1, 1, 0, 0, 1 }, { 1, 1, 1, 0, 0, 1 },
    { 3, 1, 1, 0, 0, 1 }, { 2, 1, 1, 0, 1, 1 }, { 2, 1, 1, 1, 1, 1 }, { 2, 1, 1, 2, 1, 1 }, { 2, 1, 2, 2, 1, 1 }, { 2, 1, 1, 3, 1, 1 }, { 2, 1, 2, 3, 1, 1 }, { 4, 1, 1, 0, 0, 1 },
};
#define NSUITE ((int)(sizeof SUITE / sizeof SUITE[0]))

static void *work(void *arg)
{
    (void)arg;
    while (!g_quit) {
        if (!g_busy) { usleep(30000); continue; }
        if (g_suite) {
            int i; g_nres = 0; g_total = NSUITE;
            for (i = 0; i < NSUITE && !g_stop && !g_quit; i++) { g_cur = i + 1; g_dirty = 1; run_one(&SUITE[i], &g_res[i]); log_res(i + 1, &g_res[i]); g_nres = i + 1; }
        } else {
            g_total = 1; g_cur = 1; g_dirty = 1; run_one(&g_c, &g_res[0]); log_res(0, &g_res[0]); g_nres = 1;
        }
        g_busy = 0; g_suite = 0; g_stop = 0; g_dirty = 1;
    }
    return NULL;
}

static void change(int d)
{
    switch (g_row) {
    case 0: g_c.mode = (g_c.mode + d + 5) % 5; break;
    case 1: g_c.push = !g_c.push; break;
    case 2: g_c.every = g_c.every == 1 ? 2 : 1; break;
    case 3: g_c.load = (g_c.load + d + 4) % 4; break;
    case 4: g_c.audio = !g_c.audio; break;
    case 5: g_c.fix = !g_c.fix; break;
    }
    g_dirty = 1;
}
static void on_edge(uint16_t edge, uint16_t held)
{
    (void)held;
    if (EDGE(JX_B)) { if (g_busy) { g_stop = 1; return; } g_quit = 1; exit_msg_loop(); return; }
    if (g_busy) return;
    if (EDGE(JX_UP)) { g_row = (g_row + 6) % 7; g_dirty = 1; }
    if (EDGE(JX_DOWN)) { g_row = (g_row + 1) % 7; g_dirty = 1; }
    if (EDGE(JX_LEFT)) change(-1);
    if (EDGE(JX_RIGHT)) change(1);
    if (EDGE(JX_A)) { g_suite = 0; g_stop = 0; g_busy = 1; }
    if (EDGE(JX_START)) { g_suite = 1; g_stop = 0; g_busy = 1; }
}
static void draw(void)
{
    static const char *const LBL[7] = { "КАДР / ВИД", "ВЫВОД", "ПОКАЗ", "НАГРУЗКА ЯДРА", "ЗВУК", "ФИКС ЧЁРНОГО", "ЗАПУСК" };
    char v[7][40], b[160]; int i, y;
    snprintf(v[0], 40, "%s", MODE_NAME[g_c.mode]);
    snprintf(v[1], 40, "%s", g_c.push ? "ТОЛЬКО ИГРА" : "ВЕСЬ ЭКРАН");
    snprintf(v[2], 40, "%s", g_c.every == 1 ? "КАЖДЫЙ КАДР" : "КАЖДЫЙ 2-Й");
    snprintf(v[3], 40, "%d МС/КАДР", LOADS[g_c.load]);
    snprintf(v[4], 40, "%s", g_c.audio ? "ВКЛ" : "ВЫКЛ");
    snprintf(v[5], 40, "%s", g_c.fix ? "ВКЛ" : "ВЫКЛ");
    snprintf(v[6], 40, "A = ТЕСТ 4 С");
    T_clear(ACT_RGB565(10, 14, 28));
    T_textc(240, 4, 2, ACT_RGB565(255, 220, 120), "ТЕСТ СКОРОСТИ JELLIX");
    for (i = 0; i < 7; i++) {
        unsigned short col = i == g_row ? ACT_RGB565(255, 255, 120) : ACT_RGB565(220, 220, 220);
        if (i == g_row) act_cv_fill(&g_cv, 6, 26 + i * 20 - 2, 468, 18, ACT_RGB565(40, 50, 90));
        T_text(14, 26 + i * 20, 2, col, LBL[i]); T_text(260, 26 + i * 20, 2, col, v[i]);
    }
    if (g_busy) { snprintf(b, sizeof b, "ИДЁТ ТЕСТ %d/%d ... B = ОТМЕНА", g_cur, g_total); T_textc(240, 172, 2, ACT_RGB565(120, 255, 140), b); }
    else T_textc(240, 172, 1, ACT_RGB565(170, 170, 170), "A ТЕСТ   START АВТОТЕСТ (13 РЕЖИМОВ, ~55 С)   B ВЫХОД");
    T_text(4, 190, 1, ACT_RGB565(160, 200, 255), "N ВИД  П ПОКАЗ | ЛОГИКА/ПОКАЗ К/С | МС НА КАДР: ЯДРО МАСШТАБ ВЫВОД ЗВУК");
    y = 202;
    for (i = 0; i < g_nres && i < MAXR; i++) {
        const res_t *r = &g_res[i]; uint32_t ms = r->ms ? r->ms : 1u; int row = g_nres > 10 ? i - (g_nres - 10) : i;
        unsigned lf = r->logic * 1000u / ms, sf = r->shown * 1000u / ms;
        if (row < 0) continue;
        snprintf(b, sizeof b, "%2d %s %s%s Н%d З%d Ч%d | %2u/%2u | %u %u %u %u", i + 1, MODE_NAME[r->c.mode], r->c.push ? "Р" : "Э", r->c.every == 2 ? "/2" : "  ",
                 LOADS[r->c.load], r->c.audio, r->c.fix, lf, sf, (unsigned)(r->logic ? r->t_gen / r->logic : 0), (unsigned)(r->shown ? r->t_scale / r->shown : 0),
                 (unsigned)(r->shown ? r->t_pres / r->shown : 0), (unsigned)(r->logic ? r->t_aud / r->logic : 0));
        T_text(4, y + row * 11, 1, lf >= 58 ? ACT_RGB565(130, 255, 150) : (lf >= 45 ? ACT_RGB565(255, 230, 120) : ACT_RGB565(255, 140, 120)), b);
    }
    T_present();
}
static void tick(void) { if (!g_busy && g_dirty) { g_dirty = 0; draw(); } else if (g_busy && g_dirty) { g_dirty = 0; } }

int main(int argc, const char *argv[])
{
    pthread_attr_t at; pthread_t th;
    g_logpath = "/mnt/card/jellix/perf_log.txt";
    { FILE *f = fopen(g_logpath, "wb"); if (f) { fwrite("jlxperf start\n", 1, 14, f); fclose(f); } }
    if (T_init(argc, argv, 150) != 0) return 0;
    g_on_edge = on_edge; g_on_tick = tick;
    pthread_attr_init(&at); at.stacksize = 64 * 1024;
    pthread_create(&th, &at, work, NULL);
    draw();
    T_run();
    { int w; for (w = 0; w < 80 && g_busy; w++) usleep(50000); }
    T_done();
    return 0;
}
#endif
