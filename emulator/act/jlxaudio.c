/* jlxaudio.app — «Тест звука Jellix». Проигрывает тестовые сигналы ТЕМ ЖЕ путём, что и эмулятор (act_hal_audio_submit -> ресемплер -> audiout_data),
 * с переключаемыми параметрами. Нужен, чтобы на слух выбрать лучший режим и записать его в jellix/emu.cfg (кнопка START).
 * Источники: музыка (8-бит, как в играх), тон 440, белый шум, ТИШИНА (если шипит и в тишине — виновата аппаратура/драйвер, а не игра),
 * свип 100-8000, щелчки. Кнопки: вверх/вниз — строка, влево/вправо — значение, A — пуск/стоп, L1/R1 — пресеты, START — записать в emu.cfg, B — выход. */
#ifdef JX_TARGET_ACT
#include "jlxt_common.h"
#include <pthread.h>

extern int g_ao_p32, g_ao_p33, g_ao_ring;

enum { S_MUSIC, S_TONE, S_NOISE, S_SILENCE, S_SWEEP, S_CLICK, S_N };
static const char *const SRC_NAME[S_N] = { "МУЗЫКА (как в игре)", "ТОН 440 ГЦ", "БЕЛЫЙ ШУМ", "ТИШИНА (проверка шипения)", "СВИП 100-8000 ГЦ", "ЩЕЛЧКИ 2 РАЗА/С" };
static const int RATES[3] = { 22050, 32040, 44100 };
static const int P32S[3] = { 0x200, 0x400, 0x800 };   /* 0x1000 ломает audio_open (rc=-1) — убрано */   /* RE14: P32 — НЕ громкость (клэмп 0..100 у команды 0x4D414F2A); похоже на размер сектора, стоковые ядра: 0x200/0x800 */
static const int P33S[3] = { 4, 8, 16 };
static const int LPS[4] = { 0, 100, 160, 200 };
static const int RINGS[4] = { 1, 2, 4, 6 };

typedef struct { int src, rate, p32, p33, gain, mono, lp, ring; } cfg_t;
static volatile cfg_t g_c = { S_MUSIC, 2, 0, 1, 60, 1, 1, 0 };     /* индексы в таблицах (кроме src, gain, mono) */
static volatile int g_play = 0, g_restart = 1, g_row = 0, g_saved = 0, g_dirty = 1;
static volatile uint32_t g_calls = 0, g_blk_max = 0, g_blk_sum = 0, g_frames = 0, g_open_rc = 99;
static const char *g_preset_name = "—";

static const struct { const char *n; int p32, p33, gain, mono, lp, ring; } PRESETS[6] = {
    { "1 КАК v1.15 (P32=0x200)", 0, 1, 60, 1, 1, 0 },
    { "2 P32=0x800 (как GBA)",  2, 1, 60, 1, 1, 0 },
    { "3 ЧИСТЫЙ + ЛЁГКИЙ ФИЛЬТР", 0, 1, 100, 0, 1, 0 },
    { "4 P33=4 (КАК libm1)",     0, 0, 60, 1, 1, 0 },
    { "5 БЕЗ ОБРАБОТКИ",         0, 1, 100, 0, 0, 0 },
    { "6 ТИХО 40, КОЛЬЦО 4",     0, 1, 40, 1, 1, 2 },
};
static void apply_preset(int i)
{
    g_c.p32 = PRESETS[i].p32; g_c.p33 = PRESETS[i].p33; g_c.gain = PRESETS[i].gain; g_c.mono = PRESETS[i].mono;
    g_c.lp = PRESETS[i].lp; g_c.ring = PRESETS[i].ring; g_preset_name = PRESETS[i].n; g_restart = 1; g_dirty = 1;
}

/* ---- генераторы (целочисленные, без FPU и 64-битного деления) ---- */
static uint32_t g_rng = 12345u;
static int noise16(void) { g_rng = g_rng * 1664525u + 1013904223u; return (int)(g_rng >> 16) - 32768; }
static int tri_sine(uint32_t ph)            /* парабола ~ синус за один период, амплитуда ±16384 */
{
    int x = (int)(ph >> 16), neg = x >= 32768, y;
    if (neg) x -= 32768;
    y = (x * (32768 - x)) >> 14;
    return neg ? -y : y;
}
static const int MEL[32] = { 523, 0, 659, 0, 784, 659, 523, 0, 587, 0, 698, 0, 880, 698, 587, 0,
                             659, 0, 784, 0, 988, 784, 659, 0, 523, 659, 784, 1047, 784, 659, 523, 0 };
static const int BAS[8] = { 131, 131, 175, 175, 147, 147, 196, 131 };
static uint32_t g_pl = 0, g_pb = 0, g_pt = 0, g_ps = 0, g_samp = 0;
static void gen_chunk(int16_t *o, int n, int rate)
{
    uint32_t K = 0xFFFFFFFFu / (uint32_t)rate; int i, src = g_c.src;
    uint32_t step_len = (uint32_t)rate / 5u;                           /* шаг мелодии 200 мс */
    for (i = 0; i < n; i++) {
        int v = 0; uint32_t step = (g_samp / step_len) & 31u, inb = g_samp % step_len;
        switch (src) {
        case S_MUSIC: {
            int mf = MEL[step], bf = BAS[(step >> 2) & 7u], l = 0, b = 0, nz = 0;
            if (mf) { g_pl += (uint32_t)mf * K; l = ((g_pl >> 30) & 1u) ? 5200 : -5200; if (inb > step_len * 3u / 4u) l = l / 4; }   /* квадрат */
            g_pb += (uint32_t)bf * K; { int x = (int)(g_pb >> 16); x = x < 32768 ? x : 65535 - x; b = (x - 16384) / 3; }          /* треугольник */
            if ((step & 1u) && inb < step_len / 6u) nz = noise16() / 12;                                                       /* «хэт» */
            if (!(step & 1u) && inb < step_len / 3u) nz = noise16() / 7 * (int)(step_len / 3u - inb) / (int)(step_len / 3u);   /* «бочка» (шум) */
            v = l + b + nz; break; }
        case S_TONE: g_pt += 440u * K; v = tri_sine(g_pt) / 2; break;
        case S_NOISE: v = noise16() / 4; break;
        case S_SILENCE: v = 0; break;
        case S_SWEEP: { uint32_t pos = g_samp % ((uint32_t)rate * 10u); uint32_t f = 100u + 79u * (pos / ((uint32_t)rate / 10u));
                        g_ps += f * K; v = tri_sine(g_ps) / 2; break; }
        case S_CLICK: v = (g_samp % ((uint32_t)rate / 2u) < 8u) ? 20000 : 0; break;
        }
        o[2 * i] = (int16_t)v; o[2 * i + 1] = (int16_t)v;
        g_samp++;
    }
}
static void post(int16_t *b, int pairs)        /* копия audio_post эмулятора */
{
    static int ly = 0, ry = 0; int i; int lp = LPS[g_c.lp], gain = g_c.gain, mono = g_c.mono;
    for (i = 0; i < pairs; i++) {
        int l = b[2 * i], r = b[2 * i + 1];
        if (lp > 0) { ly += ((l - ly) * (256 - lp)) >> 8; ry += ((r - ry) * (256 - lp)) >> 8; l = ly; r = ry; }
        if (mono) { l = r = (l + r) / 2; }
        l = l * gain / 100; r = r * gain / 100;
        if (l > 30000) l = 30000 + (l - 30000) / 8; if (l < -30000) l = -30000 + (l + 30000) / 8;
        if (r > 30000) r = 30000 + (r - 30000) / 8; if (r < -30000) r = -30000 + (r + 30000) / 8;
        if (l > 32767) l = 32767; if (l < -32768) l = -32768; if (r > 32767) r = 32767; if (r < -32768) r = -32768;
        b[2 * i] = (int16_t)l; b[2 * i + 1] = (int16_t)r;
    }
}

static int16_t g_chunk[1600 * 2];
static void *audio_thread(void *arg)
{
    uint32_t t0 = 0, n = 0; int opened = 0; (void)arg;
    while (!g_quit) {
        int rate = RATES[g_c.rate];
        if (g_restart) {
            if (opened) { act_hal_audio_close(&g_hal); opened = 0; }
            g_restart = 0; g_calls = 0; g_blk_max = 0; g_blk_sum = 0; g_frames = 0; g_samp = 0;
            g_ao_p32 = P32S[g_c.p32]; g_ao_p33 = P33S[g_c.p33]; g_ao_ring = RINGS[g_c.ring]; g_hal.audio_calls = 0;
            if (g_play) { g_open_rc = (uint32_t)act_hal_audio_open(&g_hal, rate, 2); opened = (g_open_rc == 0); TLf("audio_open rc=%d rate=%d p32=0x%x", (int)g_open_rc, rate, g_ao_p32); }
            t0 = act_hal_now_ms(); n = 0; g_dirty = 1;
        }
        if (!g_play || !opened) { if (opened) { act_hal_audio_close(&g_hal); opened = 0; } usleep(20000); continue; }
        {
            int cnt = rate / 60; uint32_t due = t0 + (n * 50u) / 3u, now = act_hal_now_ms(), a, b;
            if ((int)(due - now) > 0) { usleep((uint32_t)(due - now) * 1000u); }
            else if ((int)(now - due) > 200) { t0 = now; n = 0; }       /* сильно отстали — сбросить отсчёт */
            gen_chunk(g_chunk, cnt, rate); post(g_chunk, cnt);
            a = act_hal_now_ms(); act_hal_audio_submit(&g_hal, g_chunk, (size_t)cnt); b = act_hal_now_ms() - a;
            g_frames++; n++;
            (void)b;
            g_calls = g_hal.audio_calls; if (g_hal.audio_ms_max > g_blk_max) g_blk_max = g_hal.audio_ms_max;
        }
    }
    if (opened) act_hal_audio_close(&g_hal);
    return NULL;
}

static void save_cfg(void)
{
    const char *p = "/mnt/card/jellix/emu.cfg";
    T_kv_save(p, "audio_gain", g_c.gain, 0); T_kv_save(p, "audio_mono", g_c.mono, 0); T_kv_save(p, "audio_lp", LPS[g_c.lp], 0);
    T_kv_save(p, "audio_ring", RINGS[g_c.ring], 0); T_kv_save(p, "audio_p32", P32S[g_c.p32], 0); T_kv_save(p, "audio_p33", P33S[g_c.p33], 0);
    { char b[160]; snprintf(b, sizeof b, "SAVED emu.cfg: p32=0x%x p33=%d gain=%d mono=%d lp=%d ring=%d", P32S[g_c.p32], P33S[g_c.p33], g_c.gain, g_c.mono, LPS[g_c.lp], RINGS[g_c.ring]); TL(b); }
    g_saved = 1; g_dirty = 1;
}
static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static void change(int d)
{
    switch (g_row) {
    case 0: g_c.src = (g_c.src + d + S_N) % S_N; g_samp = 0; break;
    case 1: g_c.rate = (g_c.rate + d + 3) % 3; g_restart = 1; break;
    case 2: g_c.p32 = (g_c.p32 + d + 3) % 3; g_restart = 1; break;
    case 3: g_c.p33 = (g_c.p33 + d + 3) % 3; g_restart = 1; break;
    case 4: g_c.gain = clampi(g_c.gain + d * 10, 10, 100); break;
    case 5: g_c.mono = !g_c.mono; break;
    case 6: g_c.lp = (g_c.lp + d + 4) % 4; break;
    case 7: g_c.ring = (g_c.ring + d + 4) % 4; g_restart = 1; break;
    }
    g_saved = 0; g_dirty = 1; g_preset_name = "СВОИ";
}
static int g_pre = 0;
static void on_edge(uint16_t edge, uint16_t held)
{
    (void)held;
    if (EDGE(JX_B)) { g_play = 0; g_quit = 1; exit_msg_loop(); return; }
    if (EDGE(JX_UP)) { g_row = (g_row + 7) % 8; g_dirty = 1; }
    if (EDGE(JX_DOWN)) { g_row = (g_row + 1) % 8; g_dirty = 1; }
    if (EDGE(JX_LEFT)) change(-1);
    if (EDGE(JX_RIGHT)) change(1);
    if (EDGE(JX_A)) { g_play = !g_play; g_restart = 1; g_dirty = 1; }
    if (EDGE(JX_L1)) { g_pre = (g_pre + 5) % 6; apply_preset(g_pre); }
    if (EDGE(JX_R1)) { g_pre = (g_pre + 1) % 6; apply_preset(g_pre); }
    if (EDGE(JX_START)) save_cfg();
}
static void draw(void)
{
    static const char *const LBL[8] = { "ИСТОЧНИК", "ЧАСТОТА ЯДРА", "P32", "P33", "ГРОМКОСТЬ", "МОНО", "ФИЛЬТР ВЕРХОВ", "КОЛЬЦО БУФЕРОВ" };
    char v[8][40], b[100]; int i;
    snprintf(v[0], 40, "%s", SRC_NAME[g_c.src]);
    snprintf(v[1], 40, "%d ГЦ", RATES[g_c.rate]);
    snprintf(v[2], 40, "0x%x", P32S[g_c.p32]);
    snprintf(v[3], 40, "%d", P33S[g_c.p33]);
    snprintf(v[4], 40, "%d%%", g_c.gain);
    snprintf(v[5], 40, "%s", g_c.mono ? "ВКЛ" : "ВЫКЛ");
    snprintf(v[6], 40, "%s", LPS[g_c.lp] ? (LPS[g_c.lp] == 100 ? "УМЕРЕННЫЙ 100" : (LPS[g_c.lp] == 160 ? "СИЛЬНЫЙ 160" : "ОЧЕНЬ СИЛЬНЫЙ 200")) : "ВЫКЛ");
    snprintf(v[7], 40, "%d", RINGS[g_c.ring]);
    T_clear(ACT_RGB565(10, 14, 28));
    T_textc(240, 6, 2, ACT_RGB565(255, 220, 120), "МАСТЕР ЗВУКА JELLIX");
    snprintf(b, sizeof b, "ПРЕСЕТ: %s", g_preset_name); T_textc(240, 28, 2, ACT_RGB565(160, 200, 255), b);
    for (i = 0; i < 8; i++) {
        unsigned short col = i == g_row ? ACT_RGB565(255, 255, 120) : ACT_RGB565(220, 220, 220);
        if (i == g_row) act_cv_fill(&g_cv, 6, 52 + i * 24 - 2, 468, 20, ACT_RGB565(40, 50, 90));
        T_text(14, 52 + i * 24, 2, col, LBL[i]); T_text(210, 52 + i * 24, 2, col, v[i]);
    }
    snprintf(b, sizeof b, "%s   ВЫЗОВОВ %u  БЛОК. МАКС %u МС", g_play ? (g_open_rc == 0 ? "ИГРАЕТ" : "ОШИБКА ЗВУКА") : "СТОП", (unsigned)g_calls, (unsigned)g_blk_max);
    T_textc(240, 248, 2, g_play ? ACT_RGB565(120, 255, 140) : ACT_RGB565(255, 140, 120), b);
    if (g_saved) T_textc(240, 270, 2, ACT_RGB565(120, 255, 140), "ЗАПИСАНО В emu.cfg");
    T_textc(240, 292, 1, ACT_RGB565(170, 170, 170), "A ПУСК/СТОП  L1 R1 ПРЕСЕТ  START ЗАПИСАТЬ В emu.cfg  B ВЫХОД");
    T_textc(240, 306, 1, ACT_RGB565(170, 170, 170), "НАСТРОЙКА ДЕЙСТВУЕТ НА ВСЕ ЭМУЛЯТОРЫ. РЕКОМЕНДУЕТСЯ ПРЕСЕТ 5");
    T_present();
}
static void tick(void) { if (g_dirty) { g_dirty = 0; draw(); } }

int main(int argc, const char *argv[])
{
    pthread_attr_t at; pthread_t th;
    { FILE *f = fopen(g_logpath, "wb"); if (f) fclose(f); }
    TL("=== jlxaudio start ===");
    if (T_init(argc, argv, 120) != 0) return 0;
    g_on_edge = on_edge; g_on_tick = tick;
    g_pre = 4; apply_preset(4); g_dirty = 1;   /* лучший по прослушиванию — «5 БЕЗ ОБРАБОТКИ» */
    pthread_attr_init(&at); at.stacksize = 64 * 1024;
    TLf("pthread rc=%d", pthread_create(&th, &at, audio_thread, NULL), 0, 0);
    draw();
    T_run();
    { int w; for (w = 0; w < 50; w++) usleep(10000); }
    T_done();
    TL("=== jlxaudio end ===");
    return 0;
}
#endif
