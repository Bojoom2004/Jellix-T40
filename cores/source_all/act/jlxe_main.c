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
#include "act_libs.h"
#include "act_hal.h"
#include "act_font5x7.h"
#include "../core/jx_core.h"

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
static int g_run = 0, g_pause = 0, g_sel = 0, g_dirty = 1, g_frames = 0;
static uint32_t g_acc = 0, g_last = 0, g_period = 16667, g_t_fps = 0;   /* микросекунды */
static char g_msg[48]; static uint32_t g_msg_until = 0;
static int g_xmap[SW];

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
static void sram_save(void)
{
    uint8_t *p = NULL; size_t n = 0; char path[200];
    if (!g_sram_get || g_sram_get(&p, &n) != 0 || !p || n == 0) return;
    sav_path(path, sizeof path, "saves", "sav");
    L(write_file(path, p, n) == 0 ? "sram saved" : "sram save FAILED");
}
static void sram_load(void)
{
    char path[200]; size_t n = 0; uint8_t *b;
    if (!g_sram_put) return;
    sav_path(path, sizeof path, "saves", "sav");
    b = read_file(path, &n);
    if (b) { Lf("sram load rc", (unsigned)g_sram_put(b, n)); free(b); }
}
static void state_op(int save)
{
    char path[200]; size_t sz = g_api->state_size(); uint8_t *b;
    sav_path(path, sizeof path, "states", "state");
    if (sz == 0) { snprintf(g_msg, sizeof g_msg, "NO STATES"); return; }
    if (save) {
        b = (uint8_t *)malloc(sz);
        if (b && g_api->state_save(b, sz) == 0 && write_file(path, b, sz) == 0) snprintf(g_msg, sizeof g_msg, "STATE SAVED");
        else snprintf(g_msg, sizeof g_msg, "SAVE FAILED");
        if (b) free(b);
    } else {
        size_t n = 0; b = read_file(path, &n);
        if (b && g_api->state_load(b, n) == 0) snprintf(g_msg, sizeof g_msg, "STATE LOADED");
        else snprintf(g_msg, sizeof g_msg, "NO SAVED STATE");
        if (b) free(b);
    }
    g_msg_until = act_hal_now_ms() + 1500u; L(g_msg);
}

/* ---------- экран ---------- */
static void draw_frame(void)
{
    int w = 0, h = 0, st = 0, x, y, dw, dh, ox, oy; const uint16_t *v;
    v = g_api->video(&w, &h, &st);
    if (!v || w <= 0 || h <= 0) return;
    if (w * SH > h * SW) { dw = SW; dh = h * SW / w; } else { dh = SH; dw = w * SH / h; }
    ox = (SW - dw) / 2; oy = (SH - dh) / 2;
    if (g_frames <= 1) memset(g_px, 0, sizeof g_px);
    for (x = 0; x < dw; x++) g_xmap[x] = x * w / dw;
    for (y = 0; y < dh; y++) {
        const uint16_t *src = v + (size_t)(y * h / dh) * (size_t)st;
        uint16_t *dst = g_px + (size_t)(oy + y) * SW + ox;
        for (x = 0; x < dw; x++) dst[x] = src[g_xmap[x]];
    }
}
static void draw_text_c(act_canvas *c, int cx, int y, int s, unsigned short col, const char *t)
{
    int n = (int)strlen(t); act_cv_text(c, cx - n * 3 * s, y, s, col, t);
}
static void draw_overlay(void)
{
    act_canvas cv; static const char *const items[4] = { "RESUME", "SAVE STATE", "LOAD STATE", "QUIT" }; int i;
    cv.px = g_px; cv.w = SW; cv.h = SH;
    if (g_pause) {
        act_cv_fill(&cv, 130, 70, 220, 180, ACT_RGB565(20, 28, 44));
        act_cv_fill(&cv, 130, 70, 220, 2, ACT_RGB565(90, 200, 190)); act_cv_fill(&cv, 130, 248, 220, 2, ACT_RGB565(90, 200, 190));
        draw_text_c(&cv, 240, 82, 2, ACT_RGB565(200, 230, 255), "PAUSE");
        for (i = 0; i < 4; i++) {
            if (i == g_sel) act_cv_fill(&cv, 142, 112 + i * 30, 196, 24, ACT_RGB565(40, 90, 150));
            draw_text_c(&cv, 240, 118 + i * 30, 2, ACT_RGB565(255, 255, 255), items[i]);
        }
    }
    if (g_msg[0] && act_hal_now_ms() < g_msg_until) {
        act_cv_fill(&cv, 150, 8, 180, 22, ACT_RGB565(20, 28, 44));
        draw_text_c(&cv, 240, 12, 2, ACT_RGB565(255, 220, 120), g_msg);
    }
}
static void redraw(void) { if (g_run) draw_frame(); draw_overlay(); present(); g_dirty = 0; }

/* ---------- кадры ---------- */
static void quit_now(void) { sram_save(); L("quit requested"); g_run = 0; exit_msg_loop(); }

static int tick(void *p)
{
    uint32_t now, dt; int n = 0;
    (void)p;
    if (!g_run) return 0;
    now = act_hal_now_ms();
    if (g_pause) { if (g_dirty) redraw(); g_last = now; return 0; }
    dt = now - g_last; g_last = now;
    if (dt > 100u) dt = 100u;
    g_acc += dt * 1000u;
    while (g_acc >= g_period && n < 2) {
        g_api->run_frame(act_hal_input(&g_hal));
        { int16_t ab[1200]; size_t an; while ((an = g_api->audio(ab, 600)) > 0) act_hal_audio_submit(&g_hal, ab, an); }
        g_acc -= g_period; n++; g_frames++;
    }
    if (g_acc > g_period * 3u) g_acc = 0;
    if (n) {
        /* Adaptive presentation frameskip: when catching up two logic frames,
         * both are emulated but only the newest framebuffer is presented. */
        redraw();
        if (g_frames == 1) L("first frame drawn");
        if (now - g_t_fps >= 5000u && g_nlog < 300) { Lf("frames total", (unsigned)g_frames); g_t_fps = now; }
    }
    return 0;
}

static void on_key(uint32_t val, uint32_t type)
{
    uint16_t edge;
    if (g_nlog < 120) { char b[60]; snprintf(b, sizeof b, "key 0x%x type 0x%x", (unsigned)val, (unsigned)type); L(b); }
    if (val == KEY_RETURN && !g_run) {
        if (type == KEY_TYPE_SHORT_UP || type == KEY_TYPE_LONG_UP) { L("return pressed on error screen: exit"); exit_msg_loop(); }
        return;
    }
    if (val == KEY_RETURN) {
        if (type == KEY_TYPE_SHORT_UP || type == KEY_TYPE_LONG_UP) { g_pause = !g_pause; g_sel = 0; g_dirty = 1; if (g_pause) sram_save(); }
        return;
    }
    edge = act_hal_key_event(&g_hal, val, type);
    if (!g_pause && (act_hal_input(&g_hal) & (JX_BIT(JX_START) | JX_BIT(JX_SELECT))) == (JX_BIT(JX_START) | JX_BIT(JX_SELECT))) {
        g_pause = 1; g_sel = 0; g_dirty = 1; return;
    }
    if (!g_pause) return;
    if (edge & JX_BIT(JX_UP)) { g_sel = (g_sel + 3) % 4; g_dirty = 1; }
    if (edge & JX_BIT(JX_DOWN)) { g_sel = (g_sel + 1) % 4; g_dirty = 1; }
    if (edge & JX_BIT(JX_B)) { g_pause = 0; g_dirty = 1; }
    if (edge & (JX_BIT(JX_A) | JX_BIT(JX_START))) {
        g_dirty = 1;
        if (g_sel == 0) g_pause = 0;
        else if (g_sel == 1) state_op(1);
        else if (g_sel == 2) { state_op(0); g_pause = 0; }
        else quit_now();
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
        clear_key_msg_queue(-1, -1);
        break; }
    default: gui_wm_default_callback(pmsg); break;
    }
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
    L("=== jellix emulator start ===");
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
    act_hal_init(&g_hal, g_win, g_dc, SW, SH);
    act_hal_load_keymap(&g_hal);
    {   /* настройки лаунчера: cpu=0/1/2, key_raw=0/1 */
        char sb[600]; FILE *sf = fopen("/mnt/card/jellix/settings.cfg", "rb"); int cpu = 1, raw = 1; size_t sn = 0;
        if (sf) { sn = fread(sb, 1, sizeof sb - 1, sf); fclose(sf); }
        sb[sn] = 0;
        { char *q = strstr(sb, "\ncpu="); if (q) cpu = atoi(q + 5); q = strstr(sb, "\nkey_raw="); if (q) raw = atoi(q + 9); }
        g_cpu_idx = cpu; g_key_raw = raw;
        if (raw) Lf("raw keys rc", (unsigned)act_hal_raw_keys(&g_hal, 1));
        if (cpu > 0) { unsigned mn = cpu >= 2 ? 27u : 24u, mx = cpu >= 2 ? 27u : 27u; Lf("clk set rc", (unsigned)act_hal_clk_set(&g_hal, mn, mx)); g_clk_mn = mn; g_clk_mx = mx; }
    }
    register_sys_dispatcher((sys_msg_proc)sys_proc);
    fail_screen("LOADING", "JELLIX EMULATOR");
    L("screen up");
    if (!core || !rom) { L("no --core/--rom"); fail_screen("NO GAME", "BAD ARGUMENTS"); goto loop; }
    snprintf(g_romp, sizeof g_romp, "%s", rom); base_name(rom, g_name, sizeof g_name);
    L(g_romp);
    g_rom = read_file(rom, &g_rom_n);
    Lf("rom bytes", (unsigned)g_rom_n);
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
    g_sram_get = (int (*)(uint8_t **, size_t *))dlsym(g_dso, "jx_core_gb_sram");
    g_sram_put = (int (*)(const uint8_t *, size_t))dlsym(g_dso, "jx_core_gb_load_sram");
    inf = g_api->info();
    snprintf(b, sizeof b, "core %s %dx%d fps=%d mem=%u", inf->name, inf->max_w, inf->max_h, inf->fps, (unsigned)inf->mem_needed); L(b);
    mem_n = inf->mem_needed + 64u; g_mem = malloc(mem_n);
    Lf("mem malloc", (unsigned)(unsigned long)g_mem);
    if (!g_mem) { fail_screen("OUT OF MEMORY", ""); g_api = NULL; goto loop; }
    { static jx_core_env env; env.log = core_log;
      Lf("init rc", (unsigned)g_api->init(&env, g_mem, mem_n)); }
    i = g_api->load(g_rom, g_rom_n, g_romp);
    Lf("load rc", (unsigned)i);
    if (i != 0) { fail_screen("GAME NOT SUPPORTED", g_name); g_api = NULL; goto loop; }
    sram_load();
    if (inf->audio_rate > 0) {
        int arc = act_hal_audio_open(&g_hal, (int)inf->audio_rate, 2);
        Lf("audio open rc", (unsigned)arc);
    }
    if (inf->fps > 0) g_period = 1000000u / (uint32_t)inf->fps;
    g_last = act_hal_now_ms(); g_t_fps = g_last; g_run = 1;
    g_tm = set_timer(10, tick, NULL);
    Lf("timer", (unsigned)g_tm);
    L("running");
loop:
    L("message loop");
    while (get_msg(&m2) == true) dispatch_msg(&m2);
    L("loop ended");
    unregister_sys_dispatcher();
    if (g_tm >= 0) kill_timer(g_tm);
    if (g_cpu_idx > 0) act_hal_clk_clear(&g_hal, g_clk_mn, g_clk_mx);
    if (g_key_raw) act_hal_raw_keys(&g_hal, 0);
    if (g_api) { g_api->unload(); }
    if (g_dso) dlclose(g_dso);
    if (g_win) gui_wm_delete_window(g_win);
    act_hal_shutdown(&g_hal);
    applib_quit();
    act_lib_deinit();
    L("=== jellix emulator end ===");
    return 0;
}
