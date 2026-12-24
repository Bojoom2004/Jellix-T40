/* jlxt_common.h — общий каркас тестовых приложений Jellix (тест звука, тест скорости): окно 480x320, кнопки, текст, конфиг, перф-таймер.
 * Включается ровно в один .c (все функции static). */
#ifndef JLXT_COMMON_H
#define JLXT_COMMON_H
#include "include_case.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include "act_libs.h"
#include "act_hal.h"
#include "act_font5x7.h"
#include "../core/jx.h"

#define TW 480
#define TH 320
static uint16_t g_px[TW * TH];
static jx_fb g_fb = { g_px, TW, TH, TW };
static act_hal g_hal;
static int g_win = 0, g_dc = 0, g_tm = -1;
static volatile int g_quit = 0;
static const char *g_logpath = "/mnt/card/jellix/test_log.txt";

static void TL(const char *s)
{
    FILE *f = fopen(g_logpath, "ab");
    if (f) { char b[40]; int n = snprintf(b, sizeof b, "[%u] ", (unsigned)act_hal_now_ms()); fwrite(b, 1, (size_t)n, f); fwrite(s, 1, strlen(s), f); fwrite("\n", 1, 1, f); fclose(f); }
}
static void TLf(const char *fmt, int a, int b, int c)
{
    char t[200]; snprintf(t, sizeof t, fmt, a, b, c); TL(t);
}
static act_canvas g_cv = { g_px, TW, TH };
static void T_clear(unsigned short col) { act_cv_fill(&g_cv, 0, 0, TW, TH, col); }
static void T_text(int x, int y, int s, unsigned short col, const char *t) { act_cv_text(&g_cv, x, y, s, col, t); }
static void T_textc(int cx, int y, int s, unsigned short col, const char *t)
{
    int n = 0, k; for (k = 0; t[k]; k++) if (((unsigned char)t[k] & 0xC0u) != 0x80u) n++;
    act_cv_text(&g_cv, cx - n * 3 * s, y, s, col, t);
}
static void T_present(void) { if (g_dc) act_hal_video_present(&g_hal, &g_fb); }

/* простая запись key=value в emu.cfg (заменить/добавить) */
static void T_kv_save(const char *path, const char *key, int val, int hex)
{
    static char buf[4000], out[4300]; FILE *f; size_t n = 0, ol = 0, kl = strlen(key); char *line, *nx;
    f = fopen(path, "rb"); if (f) { n = fread(buf, 1, sizeof buf - 1, f); fclose(f); } buf[n] = 0;
    for (line = buf; *line; line = nx) {
        size_t ll; nx = strchr(line, '\n'); if (nx) *nx++ = 0; else nx = line + strlen(line);
        if (!strncmp(line, key, kl) && line[kl] == '=') continue;
        ll = strlen(line); if (ll && ol + ll + 2 < sizeof out) { memcpy(out + ol, line, ll); ol += ll; out[ol++] = '\n'; }
    }
    { char nl[64]; int k = hex ? snprintf(nl, sizeof nl, "%s=0x%x\n", key, (unsigned)val) : snprintf(nl, sizeof nl, "%s=%d\n", key, val);
      if (k > 0 && ol + (size_t)k < sizeof out) { memcpy(out + ol, nl, (size_t)k); ol += (size_t)k; } }
    f = fopen(path, "wb"); if (f) { fwrite(out, 1, ol, f); fclose(f); }
}

/* обработчик клавиш приложения: получает фронты нажатия (JX_BIT) и удерживаемые кнопки */
static void (*g_on_edge)(uint16_t edge, uint16_t held) = 0;
static void (*g_on_tick)(void) = 0;
static void T_win_cb(gui_wm_message_t *pmsg)
{
    switch (pmsg->msgid) {
    case WM_MSG_CREATE: break;
    case WM_MSG_KEY: {
        key_event_t *k = (key_event_t *)(pmsg->data.p);
        uint16_t edge = act_hal_key_event(&g_hal, (uint32_t)k->val, (uint32_t)k->type);
        if (edge && g_on_edge) g_on_edge(edge, act_hal_input(&g_hal));
        clear_key_msg_queue(-1, KEY_TYPE_HOLD);
        break; }
    default: gui_wm_default_callback(pmsg); break;
    }
}
static int T_tick(void *p) { (void)p; if (g_on_tick) g_on_tick(); return 0; }
static int T_sys_proc(msg_apps_t *msg)
{
    msg_reply_t t; memset(&t, 0, sizeof t);
    switch ((int)msg->type) {
    case MSG_SET_APP_FOREGROUND_SYNC: t.type = MSG_REPLY_SUCCESS; reply_sync_msg(&t); if (g_win) gui_wm_set_focus(g_win); break;
    case MSG_APP_QUIT: exit_msg_loop(); break;
    default: break;
    }
    return 0;
}

/* поднять окно/HAL; возвращает 0 при успехе. tick_ms — период таймера GUI-потока (0 = без таймера) */
static int T_init(int argc, const char *argv[], int tick_ms)
{
    if (!act_lib_init(NULL)) { act_lib_deinit(); return -1; }
    applib_init(argc, argv, APP_TYPE_GUI);
    g_win = gui_wm_create_window(0, 0, TW, TH, WM_CREATE_SHOW, T_win_cb, 0);
    if (g_win != 0) { gui_wm_set_focus(g_win); g_dc = gui_dc_get((unsigned short)g_win); }
    act_hal_init(&g_hal, g_win, g_dc, TW, TH);
    act_hal_load_keymap(&g_hal);
    act_hal_raw_keys(&g_hal, 1);
    act_hal_forbid_sleep(&g_hal, 1);
    register_sys_dispatcher((sys_msg_proc)T_sys_proc);
    if (tick_ms > 0) g_tm = set_timer(tick_ms, T_tick, NULL);
    return 0;
}
static void T_run(void)
{
    msg_apps_t m2;
    while (get_msg(&m2) == true) dispatch_msg(&m2);
    g_quit = 1;
}
static void T_done(void)
{
    unregister_sys_dispatcher();
    if (g_tm >= 0) kill_timer(g_tm);
    act_hal_raw_keys(&g_hal, 0);
    act_hal_forbid_sleep(&g_hal, 0);
    if (g_win) gui_wm_delete_window(g_win);
    act_hal_shutdown(&g_hal);
    applib_quit();
    act_lib_deinit();
}
#define EDGE(k) ((edge) & JX_BIT(k))
#endif
