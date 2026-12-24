/* jlxmem.app — «Тест памяти». Выясняет, сколько памяти можно выделить приложению.
 * A — начать. Шаг 1: самый большой ОДИН блок (1,2,4,...,64 МБ; выделить, записать, проверить, освободить).
 * Шаг 2: набирать блоки по 256 КБ, пока malloc не откажет (потолок 64 МБ), с записью/проверкой каждой страницы; затем всё освободить.
 * Журнал пишется после каждого МБ: jellix/mem_log.txt. B — выйти до начала. */
#ifdef JX_TARGET_ACT
#include "jlxt_common.h"

extern void *sys_mem_allocate(unsigned int size, unsigned int mem_flag);
extern int sys_mem_free(char *pbuf);
static volatile uint32_t g_sys = 0;
static volatile int g_state = 0, g_dirty = 1;
static volatile uint32_t g_single = 0, g_total = 0, g_bad = 0, g_blocks = 0;
static char g_msg[120] = "";
static const char *g_lp = "/mnt/card/jellix/mem_log.txt";
static void ML(const char *s) { FILE *f = fopen(g_lp, "ab"); if (f) { char b[32]; int n = snprintf(b, sizeof b, "[%u] ", (unsigned)act_hal_now_ms()); fwrite(b, 1, (size_t)n, f); fwrite(s, 1, strlen(s), f); fwrite("\n", 1, 1, f); fclose(f); } }

static int touch(unsigned char *p, size_t n, unsigned seed)
{
    size_t i; int bad = 0;
    for (i = 0; i < n; i += 4096) p[i] = (unsigned char)(seed + (i >> 12));
    for (i = 0; i < n; i += 4096) if (p[i] != (unsigned char)(seed + (i >> 12))) bad++;
    return bad;
}
static void run_test(void)
{
    static void *blk[300]; size_t sz; int n = 0, i; char b[120];
    ML("== шаг 1: один блок ==");
    for (sz = 1u << 20; sz <= (64u << 20); sz <<= 1) {
        unsigned char *p = (unsigned char *)malloc(sz);
        if (!p) { snprintf(b, sizeof b, "один блок %u МБ: ОТКАЗ", (unsigned)(sz >> 20)); ML(b); break; }
        { int bad = touch(p, sz, 7); snprintf(b, sizeof b, "один блок %u МБ: ок, ошибок записи %d", (unsigned)(sz >> 20), bad); ML(b); g_bad += (uint32_t)bad; }
        free(p); g_single = (uint32_t)(sz >> 20); g_dirty = 1;
    }
    ML("== шаг 2: блоки по 256 КБ ==");
    for (n = 0; n < 256; n++) {
        unsigned char *p = (unsigned char *)malloc(256u * 1024u);
        if (!p) { snprintf(b, sizeof b, "malloc отказал на блоке %d (набрано %u КБ)", n, (unsigned)(n * 256)); ML(b); break; }
        g_bad += (uint32_t)touch(p, 256u * 1024u, (unsigned)n);
        blk[n] = p; g_blocks = (uint32_t)(n + 1); g_total = (uint32_t)((n + 1) / 4);
        if (((n + 1) & 3) == 0) { snprintf(b, sizeof b, "набрано %u МБ", g_total); ML(b); g_dirty = 1; }
    }
    snprintf(b, sizeof b, "ИТОГ: всего набрано %u КБ в %d блоках, ошибок записи %u", (unsigned)(g_blocks * 256), n, (unsigned)g_bad); ML(b);
    for (i = 0; i < n; i++) free(blk[i]);
    ML("всё освобождено");
    /* шаг 3: СИСТЕМНАЯ память (та, из которой эмуляторы берут 20 МБ): набираем по 1 МБ через sys_mem_allocate до отказа, сразу освобождаем.
       Результат = сколько свободно у системы при запущенном только лаунчере + этом приложении. */
    ML("== шаг 3: sys_mem_allocate по 1 МБ ==");
    { static void *sb[200]; int k, m = 0;
      { FILE *mf = fopen("/proc/meminfo", "rb"); if (mf) { char mb[400]; size_t r = fread(mb, 1, sizeof mb - 1, mf); fclose(mf); mb[r] = 0; ML("/proc/meminfo:"); ML(mb); } else ML("/proc/meminfo нет"); }
      for (k = 0; k < 200; k++) { void *q = sys_mem_allocate(1u << 20, 4u); if (!q) break; sb[m++] = q; }
      g_sys = (uint32_t)m; g_dirty = 1;
      snprintf(b, sizeof b, "sys_mem: набрано %d МБ (отказ на %d-м)", m, m + 1); ML(b);
      for (k = 0; k < m; k++) sys_mem_free((char *)sb[k]);
      ML("sys_mem освобождено"); }
    g_state = 2; g_dirty = 1;
}
static void draw(void)
{
    char b[120];
    T_clear(ACT_RGB565(10, 14, 28));
    T_textc(240, 6, 2, ACT_RGB565(255, 220, 120), "ТЕСТ ПАМЯТИ");
    if (g_state == 0) {
        T_textc(240, 70, 2, ACT_RGB565(220, 220, 220), "НАЖМИТЕ A — НАЧАТЬ");
        T_textc(240, 110, 1, ACT_RGB565(180, 180, 180), "Приложение набирает память до отказа (до 64 МБ), потом освобождает.");
        T_textc(240, 126, 1, ACT_RGB565(180, 180, 180), "Займёт несколько секунд. Если приставка зависнет — удержите питание 6 с,");
        T_textc(240, 142, 1, ACT_RGB565(180, 180, 180), "журнал jellix/mem_log.txt всё равно будет записан до момента зависания.");
        T_textc(240, 170, 1, ACT_RGB565(255, 160, 120), "B — выйти.");
    } else {
        T_textc(240, 40, 2, ACT_RGB565(120, 255, 140), g_state == 1 ? "ИДЁТ ТЕСТ..." : "ГОТОВО");
        snprintf(b, sizeof b, "самый большой один блок: %u МБ", (unsigned)g_single); T_text(20, 90, 2, ACT_RGB565(255, 255, 160), b);
        snprintf(b, sizeof b, "набрано блоками: %u КБ", (unsigned)(g_blocks * 256)); T_text(20, 120, 2, ACT_RGB565(255, 255, 160), b);
        snprintf(b, sizeof b, "ошибок записи: %u", (unsigned)g_bad); T_text(20, 150, 2, ACT_RGB565(255, 255, 160), b);
        snprintf(b, sizeof b, "СВОБОДНО У СИСТЕМЫ: %u МБ", (unsigned)g_sys); T_text(20, 180, 2, ACT_RGB565(120, 255, 200), b);
        if (g_state == 2) T_textc(240, 220, 2, ACT_RGB565(120, 255, 140), "ПРИШЛИТЕ jellix/mem_log.txt");
    }
    T_present();
}
static void on_edge(uint16_t edge, uint16_t held)
{
    (void)held;
    if (g_state == 0 && EDGE(JX_B)) { g_quit = 1; exit_msg_loop(); return; }
    if (g_state == 0 && EDGE(JX_A)) { g_state = 1; draw(); run_test(); return; }
    if (g_state == 2 && (EDGE(JX_B) || EDGE(JX_A))) { g_quit = 1; exit_msg_loop(); }
}
static void tick(void) { if (g_dirty) { g_dirty = 0; draw(); } }
int main(int argc, const char *argv[])
{
    { FILE *f = fopen(g_lp, "wb"); if (f) { fwrite("jlxmem start\n", 1, 13, f); fclose(f); } }
    if (T_init(argc, argv, 200) != 0) return 0;
    g_on_edge = on_edge; g_on_tick = tick;
    draw(); T_run();
    T_done();
    return 0;
}
#endif
