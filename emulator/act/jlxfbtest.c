/* jlxfbtest.app — тест штатного пути вывода кадра через /dev/fb (по разбору ChatGPT: RESEARCH_COMPLETE + DMA_TARGET).
 * Повторяет последовательность штатного libemu.so: sys_mem_allocate(0x385800,10) -> 5 слотов по 0x96400 -> sys_get_phyaddr(слот)
 * -> ioctl 0x5012 (44 байта: ширина,высота,pitch,...,word7=1) -> 0x4660(0) -> 0x5013(3) -> 0x5015 {x,y,w,h} -> на каждый кадр 0x4667 {phys,x,y} (12 байт).
 * Ничего не пишет во флеш. Лог: /mnt/card/jellix/fbtest_log.txt, каждая строка сбрасывается на карту ДО выполнения опасного шага:
 * если приставка зависнет — последняя строка лога покажет, на каком шаге. Если экран остался искажён — выключите питанием (6 с).
 * Тесты по очереди (на экране в левом верхнем углу N белых квадратиков = номер теста, по экрану бегает вертикальная полоса):
 *   1: как штатный хост: источник 640x480, область вывода 480x320 (проверка аппаратного масштабирования)
 *   2: родной размер: источник 480x320, область 480x320
 *   3: (УДАЛЁН: в v1 именно он повесил приставку — сдвиг x,y в 0x4667 с областью 320x224 блокировал ioctl навсегда)
 *   4: родной 480x320 с паузой 33 мс между кадрами (отдельно: сколько реально блокирует ioctl 0x4667)
 *   5: как тест 2, но GUI-слой скрыт через ioctl 0x4677 {0,-1} (и потом возвращён 0x4676 {0,-1}) — на случай, если GUI закрывает видеослой
 * v2: перед тестами GUI очищается чёрным (0x0000 = color-key = прозрачный), как делает штатный хост (return_to_game_window -> clear DC -> update).
 * Для каждого теста в логе: min/avg/max мс на вызов 0x4667 и итоговый fps.  */
#ifdef JX_TARGET_ACT
#include <types.h>
#include "include_case.h"
#include "act_libs.h"
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include "act_hal.h"

#define LOG "/mnt/card/jellix/fbtest_log.txt"
extern void *sys_mem_allocate(unsigned int size, unsigned int mem_flag);
extern int sys_mem_free(char *pbuf);
extern void *sys_get_phyaddr(char *pbuf);

#define POOL_BYTES   0x385800u
#define SLOT_STRIDE  0x96400u
#define NSLOT        5

static FILE *g_log;
static void P(const char *fmt, ...)
{
    char b[240]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    if (!g_log) g_log = fopen(LOG, "w");
    if (g_log) { fputs(b, g_log); fputc('\n', g_log); fflush(g_log); fclose(g_log); g_log = fopen(LOG, "a"); }
}

static int g_fd = -1;
static char *g_pool;
static char *g_slot[NSLOT];
static unsigned g_phys[NSLOT];

/* RGB565-узор: цветные полосы, белая рамка, номер теста квадратиками, вертикальная полоса в позиции pos (0..NSLOT-1) */
static void fill_slot(uint16_t *px, int w, int h, int pos, int testno)
{
    int x, y, i; static const uint16_t bars[8] = { 0xFFFF, 0xFFE0, 0x07FF, 0x07E0, 0xF81F, 0xF800, 0x001F, 0x0001 };
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            uint16_t c = bars[(x * 8) / w];
            if (y > h * 3 / 4) c = (uint16_t)(((x * 32 / w) << 11) | ((x * 64 / w) << 5) | (x * 32 / w));   /* градиент внизу */
            px[y * w + x] = c;
        }
    }
    { int bx = (w - 16) * pos / (NSLOT - 1);                                                 /* бегущая полоса */
      for (y = 0; y < h; y++) for (x = bx; x < bx + 16 && x < w; x++) px[y * w + x] = 0x0001; }
    for (x = 0; x < w; x++) { px[x] = 0xFFFF; px[(h - 1) * w + x] = 0xFFFF; px[w + x] = 0xFFFF; px[(h - 2) * w + x] = 0xFFFF; }
    for (y = 0; y < h; y++) { px[y * w] = 0xFFFF; px[y * w + w - 1] = 0xFFFF; px[y * w + 1] = 0xFFFF; px[y * w + w - 2] = 0xFFFF; }
    for (i = 0; i < testno; i++) { int sx = 8 + i * 14; for (y = 8; y < 20; y++) for (x = sx; x < sx + 10; x++) px[y * w + x] = 0x0000; for (y = 9; y < 19; y++) for (x = sx + 1; x < sx + 9; x++) px[y * w + x] = 0xFFFF; }
}

static int run_test(int no, const char *name, int sw, int sh, int ax, int ay, int aw, int ah, int ux, int uy, int pace_ms, int frames)
{
    int cfg[11]; int area[4]; int rc, i, k; uint32_t t0, t1, tmin = 100000, tmax = 0, tsum = 0, tall0, tall1; int arg;
    P("---- ТЕСТ %d: %s  источник %dx%d, область {%d,%d,%d,%d}, submit x,y=%d,%d, пауза %d мс ----", no, name, sw, sh, ax, ay, aw, ah, ux, uy, pace_ms);
    for (i = 0; i < NSLOT; i++) fill_slot((uint16_t *)g_slot[i], sw, sh, i, no);
    P("  узор нарисован");
    memset(cfg, 0, sizeof cfg); cfg[0] = sw; cfg[1] = sh; cfg[2] = sw; cfg[7] = 1; cfg[8] = 0;
    P("  ioctl 0x5012 config ..."); rc = ioctl(g_fd, 0x5012, (int)(uintptr_t)cfg); P("    -> %d", rc);
    P("  ioctl 0x4660(0) ..."); rc = ioctl(g_fd, 0x4660, 0); P("    -> %d", rc);
    P("  ioctl 0x5013(3) ..."); arg = 3; rc = ioctl(g_fd, 0x5013, arg); P("    -> %d", rc);
    area[0] = ax; area[1] = ay; area[2] = aw; area[3] = ah;
    P("  ioctl 0x5015 area ..."); rc = ioctl(g_fd, 0x5015, (int)(uintptr_t)area); P("    -> %d", rc);
    { unsigned upd[3]; upd[0] = g_phys[0]; upd[1] = (unsigned)ux; upd[2] = (unsigned)uy;
      P("  первый submit 0x4667 {phys=0x%x,%d,%d} ...", upd[0], ux, uy);
      t0 = act_hal_now_ms(); rc = ioctl(g_fd, 0x4667, (int)(uintptr_t)upd); t1 = act_hal_now_ms(); P("    -> %d за %u мс", rc, (unsigned)(t1 - t0)); }
    usleep(2500000);   /* картинка неподвижно 2.5 с — рассмотрите */
    P("  цикл %d кадров ...", frames);
    tall0 = act_hal_now_ms();
    for (k = 0; k < frames; k++) {
        unsigned upd[3]; int s = k % NSLOT; upd[0] = g_phys[s]; upd[1] = (unsigned)ux; upd[2] = (unsigned)uy;
        t0 = act_hal_now_ms(); rc = ioctl(g_fd, 0x4667, (int)(uintptr_t)upd); t1 = act_hal_now_ms();
        { uint32_t d = t1 - t0; tsum += d; if (d < tmin) tmin = d; if (d > tmax) tmax = d; }
        if (rc != 0 && k < 3) P("    кадр %d rc=%d", k, rc);
        if (pace_ms > 0) usleep((unsigned)pace_ms * 1000u);
    }
    tall1 = act_hal_now_ms();
    P("  ИТОГ теста %d: %d кадров за %u мс -> %u кадров/10с ; ioctl 0x4667: min=%u avg=%u.%02u max=%u мс", no, frames, (unsigned)(tall1 - tall0),
      tall1 > tall0 ? (unsigned)(frames * 10000u / (tall1 - tall0)) : 0u, (unsigned)tmin, (unsigned)(tsum / frames), (unsigned)((tsum * 100u / frames) % 100u), (unsigned)tmax);
    usleep(500000);
    P("  ioctl 0x4661(0) конец видео ..."); rc = ioctl(g_fd, 0x4661, 0); P("    -> %d", rc);
    usleep(300000);
    return 0;
}

static void win_cb(gui_wm_message_t *pmsg) { (void)pmsg; }
static void gui_black(int dc)
{
    static uint16_t *z; z = (uint16_t *)malloc(480u * 320u * 2u); if (z) memset(z, 0, 480u * 320u * 2u);
    if (!z) { P("malloc чёрного кадра не удался"); return; }
    gui_dc_draw_bitmap_ext(dc, (unsigned char *)z, 0, 0, 480, 320, 2); gui_screen_update(); free(z);
}
static void blend_list(unsigned cmd, const char *what)
{
    int lst[2]; int rc; lst[0] = 0; lst[1] = -1;
    P("  ioctl 0x%x (%s) {0,-1} ...", cmd, what); rc = ioctl(g_fd, cmd, (int)(uintptr_t)lst); P("    -> %d", rc);
}
static int g_blend = 0;
static void blend_end(void)
{
    int lst[2]; int rc; if (!g_blend) return; lst[0] = 0; lst[1] = -1;
    P("ioctl 0x4677 скрыть {0,-1} ..."); rc = ioctl(g_fd, 0x4677, (int)(uintptr_t)lst); P("    -> %d", rc);
    P("ioctl 0x4679 удалить область 0 ..."); rc = ioctl(g_fd, 0x4679, 0); P("    -> %d", rc); g_blend = 0;
}
static void blend_set(int key, int alpha, const char *what)
{
    int arg[3]; int rc; arg[0] = 0; arg[1] = key; arg[2] = alpha;
    P("  ioctl 0x4678 (%s) {0,%d,%d} ...", what, key, alpha); rc = ioctl(g_fd, 0x4678, (int)(uintptr_t)arg); P("    -> %d", rc);
}
int main(int argc, char **argv)
{
    int win = 0, dc = 0;
    int i, rc; uint32_t t0, t1;
    if (!act_lib_init(NULL)) return 2;
    if (!applib_init(argc, (const char **)argv, APP_TYPE_GUI)) { act_lib_deinit(); return 2; }
    P("jlxfbtest v5 start (сборка " __DATE__ " " __TIME__ ")");
    win = gui_wm_create_window(0, 0, 480, 320, WM_CREATE_SHOW, win_cb, 0); P("окно GUI = %d", win);
    if (win) { gui_wm_set_focus(win); dc = gui_dc_get((unsigned short)win); P("dc = %d", dc); }
    if (dc) { gui_black(dc); P("GUI очищен чёрным (прозрачным)"); usleep(500000); }
    g_fd = open("/dev/fb", 2); P("open /dev/fb flags=2 -> %d", g_fd);
    if (g_fd < 0) goto out;
    { int info[16]; memset(info, 0, sizeof info); P("ioctl 0x4662 (инфо драйвера, 44 байта) ..."); rc = ioctl(g_fd, 0x4662, (int)(uintptr_t)info);
      P("  -> %d  [%d %d %d %d | %d %d | %d %d | %d %d | %d]", rc, info[0], info[1], info[2], info[3], info[4], info[5], info[6], info[7], info[8], info[9], info[10]); }
    { int at[16]; memset(at, 0, sizeof at); P("ioctl 0x4670 (атрибуты дисплея) ..."); rc = ioctl(g_fd, 0x4670, (int)(uintptr_t)at);
      P("  -> %d  [%d %d %d %d %d %d %d %d]", rc, at[0], at[1], at[2], at[3], at[4], at[5], at[6], at[7]); }
    P("sys_mem_allocate(0x%x, 10) ...", POOL_BYTES);
    g_pool = (char *)sys_mem_allocate(POOL_BYTES, 10); P("  -> %p", (void *)g_pool);
    if (!g_pool) goto out;
    memset(g_pool, 0, POOL_BYTES);
    for (i = 0; i < NSLOT; i++) {
        g_slot[i] = g_pool + (unsigned)i * SLOT_STRIDE; g_phys[i] = (unsigned)(uintptr_t)sys_get_phyaddr(g_slot[i]);
        P("  слот %d: virt=%p phys=0x%x", i, (void *)g_slot[i], g_phys[i]);
    }
    { static char *tmp; tmp = (char *)malloc(0x96000u / 2);
      if (tmp) { t0 = act_hal_now_ms(); for (i = 0; i < 10; i++) memcpy(g_slot[0], tmp, 0x96000u / 2); t1 = act_hal_now_ms();
                 P("справка: memcpy 300 КБ в слот x10 = %u мс (одна копия кадра 640x480 вдвое больше)", (unsigned)(t1 - t0)); free(tmp); } }
    /* v4: как штатный emulator.app (video_create_whole_fb_blending): 0x4675 создаёт blending-область 0 на весь экран, 0x4676 показывает.
     * Без неё видеослой не отображается (в v2/v3 её не было -> чёрный экран, а 0x4677/0x4678 давали -1). */
    { int bl[9]; int lst[2]; int inf[11];
      memset(inf, 0, sizeof inf); ioctl(g_fd, 0x4662, (int)(uintptr_t)inf);
      memset(bl, 0, sizeof bl); bl[6] = inf[0]; bl[7] = inf[1];
      P("ioctl 0x4675 создать blending {slot0, w=%d, h=%d} ...", bl[6], bl[7]); rc = ioctl(g_fd, 0x4675, (int)(uintptr_t)bl); P("    -> %d", rc);
      lst[0] = 0; lst[1] = -1;
      P("ioctl 0x4676 показать {0,-1} ..."); rc = ioctl(g_fd, 0x4676, (int)(uintptr_t)lst); P("    -> %d", rc); g_blend = 1; }
    /* v5: проверка АППАРАТНОГО масштабирования маленького кадра (экономит scale+copy в эмуляторе). Первый тест — заведомо рабочий. */
    run_test(1, "контроль: 480x320 родной", 480, 320, 0, 0, 480, 320, 0, 0, 33, 30);
    run_test(2, "HW-масштаб 320x224 -> область 456x320 по центру", 320, 224, 12, 0, 456, 320, 0, 0, 33, 40);
    run_test(3, "HW-масштаб 320x224 -> область 480x320 на весь экран", 320, 224, 0, 0, 480, 320, 0, 0, 33, 40);
    run_test(4, "HW-масштаб 256x224 -> область 364x320 (NES)", 256, 224, 58, 0, 364, 320, 0, 0, 33, 40);
    blend_end();
    P("ioctl 0x4661(0) ..."); ioctl(g_fd, 0x4661, 0);
    usleep(500000);
    P("sys_mem_free pool ..."); rc = sys_mem_free(g_pool); P("  -> %d", rc); g_pool = NULL;
out:
    blend_end();
    if (g_fd >= 0) { P("close fd"); close(g_fd); }
    if (win) gui_wm_delete_window(win);
    P("jlxfbtest end");
    if (g_log) fclose(g_log);
    applib_quit(); act_lib_deinit();
    return 0;
}
#endif
