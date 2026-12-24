/* jlxprobe.app — диагностика приставки: бенчмарк памяти, проверка сообщений msg_serv (громкость/батарея), выделение больших блоков,
 * необязательная проба /dev/fb (только если существует файл /mnt/card/jellix/probe_fb.txt). Всё пишется в /mnt/card/jellix/probe_log.txt
 * с немедленным сбросом на карту: если приставка зависнет на каком-то шаге, последняя строка лога покажет, на каком. */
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

#define LOG "/mnt/card/jellix/probe_log.txt"
extern void *sys_mem_allocate(unsigned int size, unsigned int mem_flag);
extern int sys_mem_free(char *pbuf);
extern void *sys_get_phyaddr(char *pbuf);
static FILE *g_log;
static void P(const char *fmt, ...)
{
    char b[200]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    if (!g_log) g_log = fopen(LOG, "w");
    if (g_log) { fputs(b, g_log); fputc('\n', g_log); fflush(g_log); fclose(g_log); g_log = fopen(LOG, "a"); }
}
static void bench_mem(const char *name, void *buf, size_t sz)
{
    uint32_t t0, t1; int i; volatile uint32_t sink = 0; uint32_t *w = (uint32_t *)buf; uint16_t *h = (uint16_t *)buf; size_t k, nw = sz / 4;
    static uint8_t src[256 * 1024];
    t0 = act_hal_now_ms(); for (i = 0; i < 40; i++) memcpy(buf, src, sz < sizeof src ? sz : sizeof src); t1 = act_hal_now_ms();
    P("%s: memcpy %uKB x40 = %u ms (%u MB/s)", name, (unsigned)((sz < sizeof src ? sz : sizeof src) >> 10), (unsigned)(t1 - t0), t1 > t0 ? (unsigned)((sz < sizeof src ? sz : sizeof src) * 40u / 1024u / (t1 - t0)) : 0u);
    t0 = act_hal_now_ms(); for (i = 0; i < 20; i++) for (k = 0; k < nw && k < 65536; k++) w[k] = (uint32_t)k; t1 = act_hal_now_ms();
    P("%s: 32-bit writes 256KB x20 = %u ms", name, (unsigned)(t1 - t0));
    t0 = act_hal_now_ms(); for (i = 0; i < 20; i++) for (k = 0; k < 131072 && k < sz / 2; k++) h[k] = (uint16_t)k; t1 = act_hal_now_ms();
    P("%s: 16-bit writes 256KB x20 = %u ms", name, (unsigned)(t1 - t0));
    t0 = act_hal_now_ms(); for (i = 0; i < 20; i++) for (k = 0; k < nw && k < 65536; k++) sink += w[k]; t1 = act_hal_now_ms();
    P("%s: 32-bit reads 256KB x20 = %u ms", name, (unsigned)(t1 - t0));
}
static void probe_fb(void)
{
    int fd, rc; int arg[9]; void *buf; unsigned phys;
    P("FB: start (если лог обрывается на этой строке — зависло на следующем шаге)");
    fd = open("/dev/fb", 2); P("FB: open /dev/fb = %d", fd);
    if (fd < 0) return;
    buf = sys_mem_allocate(0x385800, 10); P("FB: sys_mem_allocate(0x385800,10) = %p", buf);
    if (!buf) { close(fd); return; }
    memset(buf, 0, 480 * 320 * 2);
    phys = (unsigned)(uintptr_t)sys_get_phyaddr((char *)buf); P("FB: phys = 0x%x", phys);
    memset(arg, 0, sizeof arg); arg[0] = 320; arg[1] = 240; arg[2] = 320; arg[7] = 1;
    P("FB: ioctl 0x5012 {320,240,320,0,0,0,0,fmt=1,0} ..."); rc = ioctl(fd, 0x5012, (int)(uintptr_t)arg); P("FB: -> %d", rc);
    P("FB: ioctl 0x4660 ..."); rc = ioctl(fd, 0x4660, 0); P("FB: -> %d", rc);
    P("FB: ioctl 0x5013 mode=1 ..."); rc = ioctl(fd, 0x5013, 1); P("FB: -> %d", rc);
    { int i; uint16_t *px = (uint16_t *)buf; for (i = 0; i < 320 * 240; i++) px[i] = (uint16_t)((i % 320) < 160 ? 0xF800 : 0x001F); }
    P("FB: ioctl 0x4667 (phys=0x%x) ...", phys); rc = ioctl(fd, 0x4667, (int)(uintptr_t)&phys); P("FB: -> %d", rc);
    usleep(3000000);
    P("FB: done (экран мог остаться искажённым — перезагрузите питанием)");
    close(fd);
}
int main(int argc, char **argv)
{
    int i, vol, pct = -1, chg = 0, mv = 0; unsigned raw = 0; void *p; static const unsigned mbs[] = { 4, 8, 16, 24, 32 };
    if (!act_lib_init(NULL)) return 2;
    if (!applib_init(argc, (const char **)argv, APP_TYPE_GUI)) { act_lib_deinit(); return 2; }
    P("jlxprobe start (сборка " __DATE__ " " __TIME__ ")");
    vol = act_vol_get(NULL); P("msg_serv GET_VOLUME -> уровень 0..10 = %d (-1 = нет ответа)", vol);
    i = act_hal_read_battery(NULL, &pct, &chg, &mv, &raw); P("msg_serv HW_STATUS -> rc=%d pct=%d chg=%d mv=%d adc=0x%x", i, pct, chg, mv, raw);
    if (vol >= 0) { int r = act_vol_set(NULL, vol); P("SET_VOLUME(%d) -> %d (0 = принято)", vol, r); }
    { static char *mb; mb = (char *)malloc(1u << 20); P("malloc 1MB = %p", (void *)mb); if (mb) { bench_mem("malloc", mb, 1u << 20); free(mb); } }
    for (i = 0; i < 5; i++) {
        p = sys_mem_allocate(mbs[i] << 20, 0x4u); P("sys_mem_allocate %u MB WB = %p", mbs[i], p);
        if (p) { if (mbs[i] == 4) bench_mem("sys_mem WB", p, 4u << 20); sys_mem_free((char *)p); }
    }
    p = sys_mem_allocate(4u << 20, 0x6u); P("sys_mem_allocate 4 MB WTA = %p", p); if (p) { bench_mem("sys_mem WTA", p, 4u << 20); sys_mem_free((char *)p); }
    { FILE *f = fopen("/mnt/card/jellix/probe_fb.txt", "rb"); if (f) { fclose(f); probe_fb(); } else P("probe_fb.txt нет — проба /dev/fb пропущена"); }
    P("jlxprobe end");
    if (g_log) fclose(g_log);
    applib_quit(); act_lib_deinit();
    return 0;
}
#endif
