/* jlxl_main.c — Jellix launcher для X350/C350: кладётся в прошивку как /mnt/diska/apps/launcher/launcher.app
 * (имя защищено manager'ом: его не закрывают при запуске других приложений), слот 0x66400000.
 * Старт мгновенный: сразу заставка, затем ресурсы с SD (/mnt/card/jellix/...). Если карты ещё нет, ждёт и
 * опрашивает каждые 200 мс; никогда не завершается сам. */
#include "include_case.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include <unistd.h>
#include "act_libs.h"
#include "act_hal.h"
#include "../ui/jlxl_ui.h"
#include "../ui/jlxl_core.h"

#define SW 480
#define SH 320
#define LOGF "/mnt/card/jellix/launcher_log.txt"
#define MGR  "manager.app"

static uint16_t g_px[SW * SH];
static jx_fb g_fb = { g_px, SW, SH, SW };
static act_hal g_hal;
static int g_win = 0, g_dc = 0, g_tm = -1, g_fg = 1, g_boot = 1;
static uint32_t g_t0 = 0, g_lastwait = 0;
static int g_nlog = 0, g_nkey = 0, g_nmsg = 0;
static uint32_t g_blk_until = 0;   /* после возврата из игры игнорировать клавиши: «отпускание A» запускало игру заново */
static char g_lbuf[3000]; static int g_ll = 0;
static int g_standby_applied = -1, g_saver_applied = -1;
static uint32_t g_power_retry_at = 0;
static void L(const char *s);
static void power_apply(void)
{
    static const unsigned SAVER_MINUTES[5] = { 0, 1, 2, 5, 10 };
    static const unsigned STANDBY_MINUTES[7] = { 0, 1, 2, 5, 10, 30, 60 };
    int si = g_set.saver_idx, pi = g_set.standby_idx, rc, failed = 0; char t[88];
    uint32_t now = act_hal_now_ms();
    if (!g_fg || (g_power_retry_at && (int32_t)(now - g_power_retry_at) < 0)) return;
    if (si < 0 || si > 4) si = 0;
    if (pi < 0 || pi > 6) pi = 0;
    if (g_saver_applied != si) {
        rc = act_hal_set_screensaver_timeout(&g_hal, SAVER_MINUTES[si]);
        snprintf(t, sizeof t, "screensaver %u min -> %d", SAVER_MINUTES[si], rc); L(t);
        if (rc == 0) g_saver_applied = si; else failed = 1;
    }
    if (g_standby_applied != pi) {
        rc = act_hal_set_auto_standby(&g_hal, STANDBY_MINUTES[pi]);
        snprintf(t, sizeof t, "auto standby %u min -> %d", STANDBY_MINUTES[pi], rc); L(t);
        if (rc == 0) g_standby_applied = pi; else failed = 1;
    }
    g_power_retry_at = failed ? now + 5000u : 0u;
}
static void power_pause(void)
{
    act_hal_forbid_screensaver(&g_hal, 1);
    act_hal_forbid_auto_standby(&g_hal, 1);
    g_saver_applied = -1; g_standby_applied = -1; g_power_retry_at = 0;
}
static void power_resume(void)
{
    g_saver_applied = -1; g_standby_applied = -1; g_power_retry_at = 0;
    power_apply();
}

static void L(const char *s)
{
    FILE *f; int n; char tb[24];
    if (!s || g_nlog >= 700) return;
    g_nlog++;
    snprintf(tb, sizeof tb, "[%u] ", (unsigned)act_hal_now_ms());
    n = (int)strlen(tb);
    if (g_ll + n + 2 < (int)sizeof g_lbuf) { memcpy(g_lbuf + g_ll, tb, (size_t)n); g_ll += n; }
    n = (int)strlen(s);
    if (g_ll + n + 2 < (int)sizeof g_lbuf) { memcpy(g_lbuf + g_ll, s, (size_t)n); g_ll += n; g_lbuf[g_ll++] = '\n'; }
    f = fopen(LOGF, g_nlog <= 1 ? "w" : "a");
    if (!f) f = fopen(LOGF, "a");
    if (f) { fwrite(g_lbuf, 1, (size_t)g_ll, f); fclose(f); g_ll = 0; }
}
static void Lf(const char *a, unsigned v) { char b[120]; snprintf(b, sizeof b, "%s %u", a, v); L(b); }
static void present(void) { if (g_dc) act_hal_video_present(&g_hal, &g_fb); }
static void wiz_save_hook(void);
static int g_nredraw = 0;
static void redraw(void)
{
    uint32_t t0 = act_hal_now_ms(), dt;
    jl_draw(); present(); jl_set_dirty(0);
    dt = act_hal_now_ms() - t0; jl_set_redraw_ms(dt);
    if (g_nredraw < 25 || dt > 120u) { char b[40]; g_nredraw++; snprintf(b, sizeof b, "redraw %u ms", (unsigned)dt); L(b); }
}
/* ---- батарея / процессор / сырые клавиши ---- */
static uint32_t g_t_bat = 0, g_t_cpu = 0; static int g_cpu_applied = -1, g_raw_applied = -1, g_bat_logged = 0;
static void clk_profile(int idx, unsigned *mn, unsigned *mx) { if (idx >= 2) { *mn = 27; *mx = 27; } else { *mn = 18; *mx = 24; } }
static void bat_poll(void)
{
    int pct = -1, chg = 0, mv = 0, rc; unsigned raw = 0xffffffffu;
    rc = act_hal_read_battery(&g_hal, &pct, &chg, &mv, &raw);
    if (rc == -2) { jl_set_battery(-1, 0, 0, raw, 1); return; }
    if (rc < 0) return;
    jl_set_battery(pct, chg, mv, raw, 0);
    if (g_bat_logged < 6) { char b[80]; g_bat_logged++; snprintf(b, sizeof b, "battery %d%% chg=%d %dmV raw=0x%x", pct, chg, mv, raw); L(b); }
}
static void cpu_poll(void)
{
    int ci[5];
    if (act_hal_clk_get(&g_hal, ci) == 0) jl_set_cpu(ci[1] > 0 ? ci[1] : ci[0], ci[4]);
}
static void sys_apply(void)
{
    if (g_set.cpu_idx != g_cpu_applied) {
        unsigned mn, mx; char b[80];
        if (g_cpu_applied > 0) { clk_profile(g_cpu_applied, &mn, &mx); act_hal_clk_clear(&g_hal, mn, mx); }
        if (g_set.cpu_idx > 0) { int rc; clk_profile(g_set.cpu_idx, &mn, &mx); rc = act_hal_clk_set(&g_hal, mn, mx); snprintf(b, sizeof b, "cpu profile %d (%u..%u) rc=%d", g_set.cpu_idx, mn, mx, rc); L(b); }
        g_cpu_applied = g_set.cpu_idx; cpu_poll();
    }
    if (g_set.key_raw != g_raw_applied) {
        char b[60]; int rc = act_hal_raw_keys(&g_hal, g_set.key_raw);
        snprintf(b, sizeof b, "raw keys %d rc=%d", g_set.key_raw, rc); L(b); g_raw_applied = g_set.key_raw;
    }
}
static int launch(const jl_launch *l)
{
    msg_apps_t msg; msg_reply_t reply; int r; char b[400]; struct timespec timeout;
    if (!l || !l->path[0]) { L("launch: empty path"); return 0; }
    memset(&msg, 0, sizeof msg); memset(&reply, 0, sizeof reply);
    {
        int q = strchr(l->path, ' ') != NULL;
        int n = snprintf(msg.content, sizeof msg.content, q ? "\"%s\"%s%s" : "%s%s%s", l->path, l->arg[0] ? " " : "", l->arg);
        if (n < 0 || n >= (int)sizeof msg.content) { L("launch: command too long, rejected"); return 0; }
    }
    snprintf(b, sizeof b, "launch: %s", msg.content); L(b);
    timeout.tv_sec = 2; timeout.tv_nsec = 0;
    msg.type = MSG_CREAT_APP_SYNC;
    r = (int)send_sync_msg(MGR, &msg, &reply, &timeout);
    snprintf(b, sizeof b, "sync send=%d reply=%d", r, (int)reply.type); L(b);
    if (r && reply.type == MSG_REPLY_SUCCESS) { power_pause(); return 1; }
    L(r ? "manager rejected app launch" : "manager timeout; no retry");
    return 0;
}
static void hw_cb(int b, int v)
{
    char t[80];
    if (b >= 0) { int r = act_hal_set_brightness(&g_hal, b); snprintf(t, sizeof t, "backlight %d -> %d", b, r); L(t); }
    if (v >= 0) { int r = act_hal_audio_set_volume(&g_hal, v); snprintf(t, sizeof t, "volume %d -> %d", v, r); L(t); }
}

static void boot_step(void)
{
    uint32_t now = act_hal_now_ms(), el = now - g_t0;
    int ok = jl_res_try();
    if (ok || (jl_card_ok() && el > 8000u)) {
        char b[80];
        sys_apply();
        act_hal_load_keymap(&g_hal);
        jl_start(); g_boot = 0;
        snprintf(b, sizeof b, "ready after %u ms res=%d", (unsigned)el, ok); L(b);
        L(jl_log_line());
        jl_log_header();
        if (g_set.vol < 0) { int current_vol = act_vol_get(&g_hal); if (current_vol >= 0) g_set.vol = current_vol; }
        hw_cb(g_set.bright, g_set.vol);
        sys_apply(); bat_poll(); cpu_poll();
        power_resume();
        Lf("main_disk (0=none 2=card)", (unsigned)sys_get_main_disk());
        redraw();
        {   /* первая загрузка свежей прошивки: один раз открыть встроенный мастер кнопок */
            jl_launch fl;
            memset(&fl, 0, sizeof fl);
            jl_first_run(&fl);
            if (jl_wz_active()) redraw();
        }
        return;
    }
    if (g_lastwait == 0 || now - g_lastwait >= 1000u) {
        g_lastwait = now ? now : 1;
        jl_draw_wait((int)(el / 1000u)); present();
    }
}

static int g_usb = 0, g_usb_ok = 1, g_usb_fail = 0, g_usb_releasing = 0, g_usb_quit_retries = 0;
static uint32_t g_usb_t = 0, g_usb_release_deadline = 0;
static void usb_release_request(const char *reason)
{
    msg_apps_t m; uint32_t now = act_hal_now_ms();
    if (!g_usb || g_usb_releasing) return;
    memset(&m, 0, sizeof m); m.type = MSG_APP_QUIT;
    g_usb_releasing = 1; g_usb_quit_retries = 0; g_usb_release_deadline = now + 3000u;
    g_fg = 0; power_pause();
    L(reason ? reason : "usb: requesting usb.app exit");
    send_async_msg("usb.app", &m); /* MSG_APP_QUIT=1001; wait for manager foreground callback */
}
static void usb_returned(void)
{
    if (!g_usb && !g_usb_releasing) return;
    g_usb = 0; g_usb_releasing = 0; g_usb_fail = 0; g_usb_quit_retries = 0; g_usb_release_deadline = 0;
    g_fg = 1; power_resume(); jl_set_dirty(1); L("usb: launcher foreground confirmed by manager");
}
static void usb_watch(void)
{
    uint32_t now = act_hal_now_ms(); int ok;
    if (!g_usb) return;
    if (!g_usb_releasing && now - g_usb_t >= 1000u) {
        g_usb_t = now;
        ok = (jl_card_ok() && jl_is_dir("/mnt/card/jellix")) ? 1 : 0;
        if (ok != g_usb_ok) {
            Lf("usb watch: card readable", (unsigned)ok); g_usb_ok = ok;
            if (!ok) g_usb_fail = 1;
            else if (g_usb_fail) usb_release_request("usb: card is back; requesting usb.app exit");
        }
    }
    if (g_usb_releasing && g_usb_release_deadline && (int32_t)(now - g_usb_release_deadline) >= 0) {
        if (g_usb_quit_retries == 0) {
            msg_apps_t m; memset(&m, 0, sizeof m); m.type = MSG_APP_QUIT;
            g_usb_quit_retries = 1; g_usb_release_deadline = now + 3000u;
            L("usb: no foreground callback after 3s; retrying MSG_APP_QUIT once");
            send_async_msg("usb.app", &m);
        } else {
            g_usb_release_deadline = 0;
            L("usb: usb.app did not return launcher; no forced kill attempted");
        }
    }
}
static int tick(void *p)
{
    (void)p;
    if (!g_boot) {
        uint32_t now = act_hal_now_ms();
        power_apply(); usb_watch(); sys_apply();
        if (now - g_t_bat >= 10000u) { g_t_bat = now; if (g_fg) bat_poll(); }
        if (now - g_t_cpu >= 3000u) { g_t_cpu = now; if (g_fg) cpu_poll(); }
        if (jl_wz_active()) { int wr = jl_wz_tick(now); if (wr == 1 && !jl_wz_active()) wiz_save_hook(); else if (wr || jl_dirty()) redraw(); }
    }
    if (g_boot) boot_step();
    else if (g_fg && jl_dirty()) redraw();
    return 0;
}

static void wiz_append(char *dst, size_t cap, size_t *used, const char *fmt, ...)
{
    va_list ap; int n;
    if (!dst || !used || *used >= cap) return;
    va_start(ap, fmt); n = vsnprintf(dst + *used, cap - *used, fmt, ap); va_end(ap);
    if (n < 0) return;
    if ((size_t)n >= cap - *used) *used = cap - 1u;
    else *used += (size_t)n;
}
static void wiz_save(void)
{
    static const uint32_t DEFV[] = { ACT_KEY_PREV, ACT_KEY_NEXT, ACT_KEY_VSUB, ACT_KEY_VADD, ACT_KEY_TVOUT, ACT_KEY_CAMERA,
                                     ACT_KEY_MENU, ACT_KEY_OK, ACT_KEY_PLAYBACK, ACT_KEY_DELETE, 0x1000u, 0x2000u, 0x4u, ACT_KEY_RETURN };
    char txt[2048], p[200]; size_t n = 0; int i, j, path_rc;
    txt[0] = 0;
    wiz_append(txt, sizeof txt, &n, "# jellix keymap (мастер кнопок)\n# raw=%d\n", act_hal_raw_mode());
    for (i = 0; i < jl_wz_n(); i++) {
        uint32_t v = jl_wz_val(i); const char *nm = v ? act_key_name(v) : NULL;
        if (nm) wiz_append(txt, sizeof txt, &n, "%s=%s\n", nm, jl_wz_btn(i));
    }
    for (j = 0; j < (int)(sizeof DEFV / sizeof DEFV[0]); j++) {
        int used = 0; const char *nm = act_key_name(DEFV[j]);
        for (i = 0; i < jl_wz_n(); i++) if (jl_wz_val(i) == DEFV[j]) used = 1;
        if (!used && nm) wiz_append(txt, sizeof txt, &n, "%s=-\n", nm);
    }
    path_rc = snprintf(p, sizeof p, "%s/jellix/keymap.txt", g_root);
    if (path_rc < 0 || (size_t)path_rc >= sizeof p) { L("keymap path too long"); return; }
    L(jl_write(p, txt, n) ? "keymap saved" : "keymap SAVE FAILED");
    act_hal_load_keymap(&g_hal);
}

static void wiz_save_hook(void) { wiz_save(); redraw(); }
static void on_key(uint32_t val, uint32_t type)
{
    uint16_t edge; int ev[16], ne = 0, i; jl_launch l;
    if (g_nkey < 150) { char b[60]; g_nkey++; snprintf(b, sizeof b, "key val=0x%x type=0x%x", (unsigned)val, (unsigned)type); L(b); }
    if (!g_fg) { g_fg = 1; power_resume(); jl_set_dirty(1); }
    if (g_blk_until && (int32_t)(act_hal_now_ms() - g_blk_until) < 0) { act_hal_key_event(&g_hal, val, type); L("key ignored (just returned from app)"); return; }
    if (g_boot) return;
    if (jl_wz_active()) {                    /* мастер кнопок: нужны «сырые» коды */
        if (jl_wz_key(val, type, act_hal_now_ms()) == 1) wiz_save();
        redraw();
        return;
    }
    {
        edge = act_hal_key_event(&g_hal, val, type);
        if (edge & JX_BIT(JX_R2)) {
            int nv = act_vol_step(&g_hal, 1);
            if (nv >= 0) { g_set.vol = nv; jl_set_save(); jl_toast_ext("Громкость +"); redraw(); }
            else { L("volume up failed: /dev/ada unavailable"); jl_toast_ext("Громкость недоступна"); redraw(); }
            return;
        }
        if (edge & JX_BIT(JX_L2)) {
            int nv = act_vol_step(&g_hal, -1);
            if (nv >= 0) { g_set.vol = nv; jl_set_save(); jl_toast_ext("Громкость -"); redraw(); }
            else { L("volume down failed: /dev/ada unavailable"); jl_toast_ext("Громкость недоступна"); redraw(); }
            return;
        }
        if (edge & JX_BIT(JX_UP)) ev[ne++] = JK_UP;
        if (edge & JX_BIT(JX_DOWN)) ev[ne++] = JK_DOWN;
        if (edge & JX_BIT(JX_LEFT)) ev[ne++] = JK_LEFT;
        if (edge & JX_BIT(JX_RIGHT)) ev[ne++] = JK_RIGHT;
        if (edge & (JX_BIT(JX_A) | JX_BIT(JX_START))) ev[ne++] = JK_OK;
        if (edge & JX_BIT(JX_B)) ev[ne++] = JK_BACK;
        if (edge & JX_BIT(JX_X)) ev[ne++] = JK_FAV;
        if (edge & (JX_BIT(JX_Y) | JX_BIT(JX_SELECT))) ev[ne++] = JK_MENU;
        if (edge & JX_BIT(JX_L1)) ev[ne++] = JK_PGUP;
        if (edge & JX_BIT(JX_R1)) ev[ne++] = JK_PGDN;
    }
    for (i = 0; i < ne; i++) {
        memset(&l, 0, sizeof l);
        if (jl_key(ev[i], &l)) {
            if (launch(&l)) { g_fg = 0; return; }
            L("launch failed"); jl_toast_ext("Не запустилось: приложение занято");
        }
    }
    if (ne && jl_dirty()) redraw();
}

static void win_cb(gui_wm_message_t *pmsg)
{
    switch (pmsg->msgid)
    {
    case WM_MSG_CREATE: break;
    case WM_MSG_KEY: {
        key_event_t *k = (key_event_t *)(pmsg->data.p);
        on_key((uint32_t)k->val, (uint32_t)k->type);
        if (!jl_wz_active()) clear_key_msg_queue(-1, KEY_TYPE_HOLD);   /* лишние повторы; нажатия и отпускания не трогаем */
        break; }
    default: gui_wm_default_callback(pmsg); break;
    }
}

static int sys_proc(msg_apps_t *msg)
{
    msg_reply_t t;
    if (!msg) { L("sys_proc: NULL message"); return -1; }
    if (g_nmsg < 150) { g_nmsg++; Lf("msg", (unsigned)msg->type); }
    if ((int)msg->type == 2013) {   /* вернулись из приложения (номер по логам устройства) */
        g_blk_until = act_hal_now_ms() + 900u; if (!g_blk_until) g_blk_until = 1u;
        remove("/mnt/card/jellix/mode1_running.flag");
        act_hal_key_tone(&g_hal, 0);
    }
    memset(&t, 0, sizeof t);
    switch ((int)msg->type)
    {
    case MSG_SET_APP_FOREGROUND_SYNC:
        t.type = MSG_REPLY_SUCCESS; reply_sync_msg(&t);
        if (g_usb || g_usb_releasing) usb_returned(); else { g_fg = 1; power_resume(); } g_raw_applied = -1; if (g_win) gui_wm_set_focus(g_win); jl_set_dirty(1); break;
    case MSG_SET_APP_FOREGROUND:
        if (g_usb || g_usb_releasing) usb_returned(); else { g_fg = 1; power_resume(); } g_raw_applied = -1; if (g_win) gui_wm_set_focus(g_win); jl_set_dirty(1); break;
    case MSG_SET_APP_BACKGROUND_SYNC:
        t.type = MSG_REPLY_SUCCESS; reply_sync_msg(&t); g_fg = 0; power_pause(); break;
    case MSG_SET_APP_BACKGROUND:   /* async form: do not send a synchronous reply */
        g_fg = 0; power_pause(); break;
    case MSG_ACTIVE_SYNC: t.type = MSG_REPLY_SUCCESS; reply_sync_msg(&t); if (g_usb || g_usb_releasing) usb_returned(); else { g_fg = 1; power_resume(); } jl_set_dirty(1); break;
    case MSG_APP_QUIT: L("quit"); exit_msg_loop(); break;
    case MSG_USB_B_IN: {      /* кабель к ПК при включённой консоли: открыть usb.app (режим U-диска), как штатный лаунчер */
        jl_launch ul;
        if (g_usb || g_usb_releasing) { L("usb cable in: session already active"); break; }
        memset(&ul, 0, sizeof ul);
        if (jl_fexists("/mnt/diska/apps/usb/usb.app")) {
            strcpy(ul.path, "/mnt/diska/apps/usb/usb.app"); strcpy(ul.arg, "udisk");
            L("usb cable in: launching usb.app");
            if (launch(&ul)) { g_fg = 0; g_usb = 1; g_usb_ok = 1; g_usb_fail = 0; g_usb_t = act_hal_now_ms(); }
        } else L("usb cable in: usb.app not found");
        break; }
    case MSG_USB_B_OUT: L("usb cable out (MSG_USB_B_OUT=1012)"); if (g_usb) usb_release_request("usb: MSG_USB_B_OUT received; requesting usb.app exit"); break;
    default: break;
    }
    return 0;
}

int main(int argc, const char *argv[])
{
    msg_apps_t m2; int i; char b[200];
    L("=== jellix launcher start ===");
    for (i = 0; i < argc && i < 4; i++) { snprintf(b, sizeof b, "argv[%d]=%s", i, argv[i]); L(b); }
    if (!act_lib_init(NULL)) { L("lib init failed"); act_lib_deinit(); return 0; }
    Lf("applib_init", (unsigned)applib_init(argc, argv, APP_TYPE_GUI));
    g_win = gui_wm_create_window(0, 0, SW, SH, WM_CREATE_SHOW, win_cb, 0);
    Lf("window", (unsigned)g_win);
    if (g_win != 0) { gui_wm_set_focus(g_win); g_dc = gui_dc_get((unsigned short)g_win); }
    act_hal_init(&g_hal, g_win, g_dc, SW, SH);
    L(act_hal_key_tone(&g_hal, 0) == 0 ? "key tone off: msg_serv answered" : "key tone off: no answer");
    jl_init("/mnt/card", &g_fb);
    jl_set_logger(L); jl_set_present(present); jl_set_hw(hw_cb);
    g_t0 = act_hal_now_ms();
    jl_draw_wait(0); present();       /* мгновенная заставка */
    boot_step();                      /* если карта уже готова — сразу главный экран */
    register_sys_dispatcher((sys_msg_proc)sys_proc);
    g_tm = set_timer(200, tick, NULL);
    L("message loop");
    while (get_msg(&m2) == true) dispatch_msg(&m2);
    unregister_sys_dispatcher();
    act_hal_raw_keys(&g_hal, 0);
    if (g_tm >= 0) kill_timer(g_tm);
    if (g_win) gui_wm_delete_window(g_win);
    act_hal_shutdown(&g_hal);
    applib_quit();
    act_lib_deinit();
    L("=== jellix launcher end ===");
    return 0;
}
