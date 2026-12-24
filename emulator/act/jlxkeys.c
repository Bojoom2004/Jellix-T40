/* jlxkeys.app — «Тест кнопок». Выясняет, что отдаёт драйвер /dev/key при нескольких нажатых кнопках сразу.
 * Порядок: A — отключить сервер клавиш msg_serv (msg 4036) и читать /dev/key самим 3 фазы по 25 с:
 *   фаза 1: read(fd,buf,12) без настройки; фаза 2: после ioctl 0x4005 (как стоковый libemu: {1,0},{1,1},{2,0},{2,1});
 *   фаза 3: read 4 байта. Во время теста нажимайте кнопки по одной и по две-три сразу (вправо+A, влево+B и т.д.).
 * Выход: автоматически через ~80 с (сервер клавиш ВОЗВРАЩАЕТСЯ), или B до начала теста. Журнал: jellix/keys_log.txt. */
#ifdef JX_TARGET_ACT
#include "jlxt_common.h"
#include <pthread.h>
#include <fcntl.h>

static volatile int g_state = 0, g_phase = 0, g_done = 0;        /* state: 0 ждём A, 1 идёт тест, 2 конец */
static volatile uint32_t g_last[4][3], g_cnt[4], g_maxbits[4], g_n[4];
static volatile uint32_t g_t0 = 0; static volatile int g_dirty = 1;
static const char *g_lp = "/mnt/card/jellix/keys_log.txt";
static void KL(const char *s) { FILE *f = fopen(g_lp, "ab"); if (f) { fwrite(s, 1, strlen(s), f); fwrite("\n", 1, 1, f); fclose(f); } }
static int bits(uint32_t v) { int c = 0; while (v) { c += (int)(v & 1u); v >>= 1; } return c; }

static void *reader(void *arg)
{
    int fd, n, ph; uint32_t rec[3]; char b[160]; (void)arg;
    fd = open("/dev/key", 2);
    snprintf(b, sizeof b, "open /dev/key fd=%d", fd); KL(b);
    if (fd < 0) { g_state = 2; return NULL; }
    for (ph = 1; ph <= 3 && !g_quit; ph++) {
        uint32_t tend, logged = 0; int rc;
        g_phase = ph; g_dirty = 1;
        if (ph == 2) {                                   /* настройка драйвера, как в libemu (0x50800570) */
            unsigned char e[4][8]; int i; memset(e, 0, sizeof e);
            e[0][0] = 1; e[0][1] = 0; e[1][0] = 1; e[1][1] = 1; e[2][0] = 2; e[2][1] = 0; e[3][0] = 2; e[3][1] = 1;
            for (i = 0; i < 4; i++) { rc = ioctl(fd, 0x4005, (unsigned long)e[i]); snprintf(b, sizeof b, "ioctl 0x4005 #%d rc=%d", i, rc); KL(b); }
            rc = ioctl(fd, 0x4003, 1UL); snprintf(b, sizeof b, "ioctl 0x4003 режим 1 (12 байт, как libemu) rc=%d", rc); KL(b);
        }
        if (ph == 3) { rc = ioctl(fd, 0x4003, 2UL); snprintf(b, sizeof b, "ioctl 0x4003 режим 2 (4 байта с тегом) rc=%d", rc); KL(b); }
        tend = act_hal_now_ms() + 25000u;
        while (!g_quit && (int)(tend - act_hal_now_ms()) > 0) {
            rec[0] = rec[1] = rec[2] = 0;
            n = (int)read(fd, rec, ph == 3 ? 4 : 12);
            if (n <= 0) { usleep(4000); continue; }
            g_cnt[ph]++; g_last[ph][0] = rec[0]; g_last[ph][1] = rec[1]; g_last[ph][2] = rec[2]; g_n[ph] = (uint32_t)n;
            { uint32_t m = n == 4 ? rec[0] : rec[1]; int bc = bits(m & 0x3fffu); if ((uint32_t)bc > g_maxbits[ph]) g_maxbits[ph] = (uint32_t)bc; }
            if (logged < 150) { snprintf(b, sizeof b, "[%u] ph%d n=%d  %08x %08x %08x", (unsigned)act_hal_now_ms(), ph, n, (unsigned)rec[0], (unsigned)rec[1], (unsigned)rec[2]); KL(b); logged++; }
            g_dirty = 1;
        }
    }
    ioctl(fd, 0x4003, 0UL);
    close(fd);
    g_state = 2; g_done = 1; g_dirty = 1;
    return NULL;
}
static void draw(void)
{
    char b[120]; int ph;
    T_clear(ACT_RGB565(10, 14, 28));
    T_textc(240, 6, 2, ACT_RGB565(255, 220, 120), "ТЕСТ КНОПОК /dev/key");
    if (g_state == 0) {
        T_textc(240, 60, 2, ACT_RGB565(220, 220, 220), "НАЖМИТЕ A — НАЧАТЬ (~80 С)");
        T_textc(240, 90, 1, ACT_RGB565(180, 180, 180), "Сервер клавиш на это время отключается и сам ВОЗВРАЩАЕТСЯ в конце.");
        T_textc(240, 106, 1, ACT_RGB565(180, 180, 180), "3 фазы по 25 с. В каждой жмите кнопки по одной, потом по две-три сразу:");
        T_textc(240, 122, 1, ACT_RGB565(180, 180, 180), "ВПРАВО+A, ВЛЕВО+B, ВВЕРХ+X, START+SELECT, L1+R1.");
        T_textc(240, 150, 1, ACT_RGB565(255, 160, 120), "Не выключайте приставку во время теста. B — выйти, пока тест не начат.");
    } else {
        snprintf(b, sizeof b, "%s  ФАЗА %d/3", g_state == 1 ? "ИДЁТ ТЕСТ" : "ГОТОВО", g_phase); T_textc(240, 36, 2, ACT_RGB565(120, 255, 140), b);
        for (ph = 1; ph <= 3; ph++) {
            snprintf(b, sizeof b, "Ф%d: записей %u  байт %u  макс.кнопок разом %u", ph, (unsigned)g_cnt[ph], (unsigned)g_n[ph], (unsigned)g_maxbits[ph]);
            T_text(10, 70 + (ph - 1) * 44, 1, ACT_RGB565(255, 255, 160), b);
            snprintf(b, sizeof b, "   последняя: %08X %08X %08X", (unsigned)g_last[ph][0], (unsigned)g_last[ph][1], (unsigned)g_last[ph][2]);
            T_text(10, 82 + (ph - 1) * 44, 2, ACT_RGB565(220, 220, 220), b);
        }
        if (g_state == 2) T_textc(240, 240, 2, ACT_RGB565(120, 255, 140), "ПРИШЛИТЕ jellix/keys_log.txt");
    }
    T_present();
}
static void on_edge(uint16_t edge, uint16_t held)
{
    (void)held;
    if (g_state == 0 && EDGE(JX_B)) { g_quit = 1; exit_msg_loop(); return; }
    if (g_state == 0 && EDGE(JX_A)) {
        pthread_attr_t at; pthread_t th; int rc;
        rc = act_hal_key_server(&g_hal, 0); { char b[80]; snprintf(b, sizeof b, "key server disable rc=%d", rc); KL(b); }
        g_state = 1; g_t0 = act_hal_now_ms(); g_dirty = 1;
        pthread_attr_init(&at); at.stacksize = 32 * 1024;
        pthread_create(&th, &at, reader, NULL);
    }
    if (g_state == 2) { act_hal_key_server(&g_hal, 1); g_quit = 1; exit_msg_loop(); }
}
static void tick(void)
{
    if (g_state == 1 && (int)(act_hal_now_ms() - g_t0) > 82000) { g_state = 2; g_done = 1; g_dirty = 1; }
    if (g_state == 2 && g_done == 1) { int rc = act_hal_key_server(&g_hal, 1); char b[64]; snprintf(b, sizeof b, "key server enable rc=%d", rc); KL(b); g_done = 2; }
    if (g_dirty) { g_dirty = 0; draw(); }
}
int main(int argc, const char *argv[])
{
    g_logpath = "/mnt/card/jellix/keys_log.txt";
    { FILE *f = fopen(g_lp, "wb"); if (f) { fwrite("jlxkeys start\n", 1, 14, f); fclose(f); } }
    if (T_init(argc, argv, 200) != 0) return 0;
    g_on_edge = on_edge; g_on_tick = tick;
    draw(); T_run();
    act_hal_key_server(&g_hal, 1);                       /* на всякий случай вернуть сервер клавиш при любом выходе */
    T_done();
    return 0;
}
#endif
