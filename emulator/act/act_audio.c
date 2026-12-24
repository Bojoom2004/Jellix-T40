/* act_audio.c — см. act_audio.h. Таблица синуса 256 точек (амплитуда 8192), линейная интерполяция по 8 младшим старшим битам фазы. */
#include "act_audio.h"
#include <string.h>

static const int16_t SINE256[256] = {
    0, 201, 402, 603, 803, 1003, 1202, 1401, 1598, 1795, 1990, 2185, 2378, 2570, 2760, 2948,
    3135, 3320, 3503, 3683, 3862, 4038, 4212, 4383, 4551, 4717, 4880, 5040, 5197, 5351, 5501, 5649,
    5793, 5933, 6070, 6203, 6333, 6458, 6580, 6698, 6811, 6921, 7027, 7128, 7225, 7317, 7405, 7489,
    7568, 7643, 7713, 7779, 7839, 7895, 7946, 7993, 8035, 8071, 8103, 8130, 8153, 8170, 8182, 8190,
    8192, 8190, 8182, 8170, 8153, 8130, 8103, 8071, 8035, 7993, 7946, 7895, 7839, 7779, 7713, 7643,
    7568, 7489, 7405, 7317, 7225, 7128, 7027, 6921, 6811, 6698, 6580, 6458, 6333, 6203, 6070, 5933,
    5793, 5649, 5501, 5351, 5197, 5040, 4880, 4717, 4551, 4383, 4212, 4038, 3862, 3683, 3503, 3320,
    3135, 2948, 2760, 2570, 2378, 2185, 1990, 1795, 1598, 1401, 1202, 1003, 803, 603, 402, 201,
    0, -201, -402, -603, -803, -1003, -1202, -1401, -1598, -1795, -1990, -2185, -2378, -2570, -2760, -2948,
    -3135, -3320, -3503, -3683, -3862, -4038, -4212, -4383, -4551, -4717, -4880, -5040, -5197, -5351, -5501, -5649,
    -5793, -5933, -6070, -6203, -6333, -6458, -6580, -6698, -6811, -6921, -7027, -7128, -7225, -7317, -7405, -7489,
    -7568, -7643, -7713, -7779, -7839, -7895, -7946, -7993, -8035, -8071, -8103, -8130, -8153, -8170, -8182, -8190,
    -8192, -8190, -8182, -8170, -8153, -8130, -8103, -8071, -8035, -7993, -7946, -7895, -7839, -7779, -7713, -7643,
    -7568, -7489, -7405, -7317, -7225, -7128, -7027, -6921, -6811, -6698, -6580, -6458, -6333, -6203, -6070, -5933,
    -5793, -5649, -5501, -5351, -5197, -5040, -4880, -4717, -4551, -4383, -4212, -4038, -3862, -3683, -3503, -3320,
    -3135, -2948, -2760, -2570, -2378, -2185, -1990, -1795, -1598, -1401, -1202, -1003, -803, -603, -402, -201,
};

void act_sine_init(act_sine *s) { if (s) s->phase = 0; }
void act_sine_fill(act_sine *s, int16_t *dst, int frames) {
    int i;
    if (!s || !dst) return;
    for (i = 0; i < frames; i++) {
        uint32_t ph = s->phase;
        uint32_t idx = ph >> 24, nxt = (idx + 1u) & 255u;
        int32_t frac = (int32_t)((ph >> 16) & 255u);                    /* 0..255 */
        int32_t a = SINE256[idx], b = SINE256[nxt];
        int16_t v = (int16_t)(a + (((b - a) * frac) / 256));
        dst[2 * i] = v; dst[2 * i + 1] = v;
        s->phase = ph + ACT_SINE_INC_440_44100;
    }
}

int g_ao_p32 = 0x200, g_ao_p33 = 8;   /* штатные libg1/libsfc: 0x800 и 8; libm1: 0x800 и 4; тест-приложение: 0x200 и 8 (настраивается emu.cfg audio_p32/audio_p33) */

#ifdef JX_TARGET_ACT
#include "include_case.h"        /* dlopen/dlclose (ucos/dlfcn.h). sound.h НЕ включаем. */
#include <stdio.h>

/* свои прототипы (заглушки sound_api.a: audiout_open (21,4), audiout_cmd (21,5), audiout_data (21,6), audiout_close (21,7)) */
extern void *act_ao_open(void) __asm__("audiout_open");
extern int   act_ao_cmd(void *h, unsigned int cmd, unsigned long arg) __asm__("audiout_cmd");
extern int   act_ao_data(void *h, void *desc) __asm__("audiout_data");
extern void  act_ao_close(void *h) __asm__("audiout_close");

static void L(act_audio_log_fn log, const char *s) { if (log) log(s); }

int act_audio_start(act_audio *a, act_audio_log_fn log) {
    char t[160]; int p[3]; int rc, first = 0;
    if (!a) return -1;
    memset(a, 0, sizeof *a);
    a->lib = dlopen("libsound.so", 1);
    sprintf(t, "audio: dlopen(\"libsound.so\",1) -> 0x%x", (unsigned int)(unsigned long)a->lib); L(log, t);
    if (a->lib == NULL) {
        a->lib = dlopen("/mnt/sdisk/libsound.so", 1);
        sprintf(t, "audio: dlopen(\"/mnt/sdisk/libsound.so\",1) -> 0x%x", (unsigned int)(unsigned long)a->lib); L(log, t);
    }
    L(log, "audio: about to audiout_open (21,4)");
    a->ao = act_ao_open();
    sprintf(t, "audio: audiout_open -> 0x%x", (unsigned int)(unsigned long)a->ao); L(log, t);
    if (a->ao == NULL) {
        if (a->lib) { dlclose(a->lib); a->lib = NULL; }
        return 2;
    }
    p[0] = 2; p[1] = 44100; p[2] = 0;
    rc = act_ao_cmd(a->ao, AO_X_INIT, (unsigned long)p);
    sprintf(t, "audio: cmd INIT {2,44100,0} -> %d", rc); L(log, t); if (rc && !first) first = 3;
    rc = act_ao_cmd(a->ao, AO_X_P32, (unsigned long)g_ao_p32);
    sprintf(t, "audio: cmd P32=0x%x -> %d", g_ao_p32, rc); L(log, t); if (rc && !first) first = 4;
    rc = act_ao_cmd(a->ao, AO_X_P33, (unsigned long)g_ao_p33);
    sprintf(t, "audio: cmd P33=%d -> %d", g_ao_p33, rc); L(log, t); if (rc && !first) first = 5;
    rc = act_ao_cmd(a->ao, AO_X_PLAY, 0ul);
    sprintf(t, "audio: cmd PLAY -> %d", rc); L(log, t); if (rc && !first) first = 6;
    if (first != 0) {
        act_ao_close(a->ao); a->ao = NULL;
        if (a->lib) { dlclose(a->lib); a->lib = NULL; }
        a->started = 0;
        return first;
    }
    a->started = 1;
    return 0;
}
int act_audio_query(act_audio *a, int *rc, int *v) {
    int val = 0, r;
    if (!a || !a->ao) return -1;
    r = act_ao_cmd(a->ao, AO_X_QUERY, (unsigned long)&val);
    if (rc) *rc = r;
    if (v) *v = val;
    return 0;
}
int act_audio_data(act_audio *a, const int32_t *left, const int32_t *right, int d6, int frames) {
    int d[9];
    int i;
    if (!a || !a->ao || !left || !right || frames <= 0) return -1;
    for (i = 0; i < 9; i++) d[i] = 0;
    /* Exact stock SoundFeedStreamData ABI: a0=left buffer, a1=right buffer,
       a2=sample count per channel, a3=0 -> descriptor words 0,1,6,7,8. */
    d[0] = (int)(unsigned long)left;
    d[1] = (int)(unsigned long)right;
    d[6] = d6;
    d[7] = frames;
    d[8] = 0;
    return act_ao_data(a->ao, d);
}
void act_audio_stop(act_audio *a, act_audio_log_fn log) {
    char t[100];
    if (!a) return;
    if (a->ao) { act_ao_close(a->ao); L(log, "audio: audiout_close done"); a->ao = NULL; }
    if (a->lib) { int rc = dlclose(a->lib); sprintf(t, "audio: dlclose -> %d", rc); L(log, t); a->lib = NULL; }
    a->started = 0;
}
#endif
