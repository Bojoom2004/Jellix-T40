/* Хост-тест ядра jx_core_api на ПК (нативный gcc): host_core ROM [кадров] [ключ=значение ...]
 * Проверяет: info/init/load, N кадров, ненулевой кадр, звук, настройки, save->load->save (побитно), SRAM. НЕ заменяет проверку на консоли. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "jx_core.h"
#include "jx_opts.h"
extern const jx_core_api *jx_core_get_api(void);
int jx_core_option_count(void) __attribute__((weak)); const jx_option *jx_core_option_get(int) __attribute__((weak)); int jx_core_option_set(const char *, const char *) __attribute__((weak));
size_t jx_core_sram_size(void) __attribute__((weak)); void *jx_core_sram_data(void) __attribute__((weak));
static void lg(int l, const char *m) { fprintf(stderr, "[core %d] %s\n", l, m); }
static unsigned long fnv(const void *p, size_t n) { const uint8_t *b = p; unsigned long h = 1469598103934665603UL; while (n--) h = (h ^ *b++) * 1099511628211UL; return h; }
int main(int argc, char **argv) {
    const jx_core_api *a = jx_core_get_api(); const jx_core_info *in; jx_core_env env = { lg };
    FILE *f; uint8_t *rom; long sz; void *mem; int frames = argc > 2 ? atoi(argv[2]) : 300, i, w = 0, h = 0, st = 0, fails = 0;
    size_t audio_total = 0; int16_t ab[4096 * 2]; const uint16_t *v; int nonblank = 0; uint16_t first = 0;
    if (argc < 2) return 2;
    in = a->info();
    printf("core: %s ext=%s max=%ux%u fps=%u rate=%u mem=%lu api=%u\n", in->name, in->extensions, in->max_w, in->max_h, in->fps, in->audio_rate, (unsigned long)in->mem_needed, a->api_version);
    f = fopen(argv[1], "rb"); if (!f) { perror("rom"); return 2; }
    fseek(f, 0, SEEK_END); sz = ftell(f); fseek(f, 0, SEEK_SET); rom = malloc(sz); if (fread(rom, 1, sz, f) != (size_t)sz) return 2; fclose(f);
    mem = calloc(1, in->mem_needed);
    if (a->init(&env, mem, in->mem_needed)) { puts("FAIL init"); return 1; }
    for (i = 3; i < argc; i++) { char *e = strchr(argv[i], '='); if (e) { *e = 0; printf("set %s=%s -> %d\n", argv[i], e + 1, jx_core_option_set ? jx_core_option_set(argv[i], e + 1) : -99); } }
    if (a->load(rom, sz, argv[1])) { puts("FAIL load"); return 1; }
    for (i = 0; i < frames; i++) {
        size_t n;
        a->run_frame(i & 16 ? 0x0010 : 0);
        while ((n = a->audio(ab, 4096)) > 0) audio_total += n;
        v = a->video(&w, &h, &st);
        if (v && !i) first = v[0];
    }
    v = a->video(&w, &h, &st);
    if (!v) { puts("FAIL video NULL"); fails++; } else { int x, y; first = v[0]; for (y = 0; y < h; y++) for (x = 0; x < w; x++) if (v[y * st + x] != first) nonblank++; }
    printf("video %dx%d stride %d px0=0x%04x non-uniform=%d audio_pairs=%lu (%.1f/frame)\n", w, h, st, first, nonblank, (unsigned long)audio_total, (double)audio_total / frames);
    { int n = jx_core_option_count ? jx_core_option_count() : 0; printf("options: %d\n", n); for (i = 0; i < n && i < 40; i++) { const jx_option *o = jx_core_option_get(i); printf("  %s [%s] = %s\n", o->key, o->values, o->current); } }
    { size_t ss = a->state_size(); uint8_t *s1 = malloc(ss + 16), *s2 = malloc(ss + 16), *s3 = malloc(ss + 16); unsigned long h1, h2, h3;
      printf("state_size=%lu\n", (unsigned long)ss);
      memset(s1, 0, ss); memset(s2, 0, ss); memset(s3, 0, ss);
      if (!ss || a->state_save(s1, ss)) { puts("FAIL state_save"); fails++; }
      else { for (i = 0; i < 30; i++) a->run_frame(0x0020); if (a->state_load(s1, ss)) { puts("FAIL state_load"); fails++; } else { a->state_save(s2, ss); h1 = fnv(s1, ss); h2 = fnv(s2, ss);
          printf("state save->load->save %s (%lx %lx)\n", memcmp(s1, s2, ss) ? "DIFF" : "identical", h1, h2);
          a->state_load(s2, ss); a->state_save(s3, ss); h3 = fnv(s3, ss); printf("2nd round %s\n", memcmp(s2, s3, ss) ? "DIFF" : "identical"); (void)h3; }
        /* повреждённое состояние должно отклоняться (если у ядра есть CRC) */
        s1[ss / 2] ^= 0x55; printf("corrupt state load rc=%d (ожидается -1 при наличии CRC)\n", a->state_load(s1, ss)); } }
    if (jx_core_sram_size) { size_t sn = jx_core_sram_size(); printf("sram size=%lu data=%p\n", (unsigned long)sn, jx_core_sram_data()); }
    a->reset(); for (i = 0; i < 20; i++) a->run_frame(0); puts("reset+20 frames ok");
    a->unload(); puts(fails ? "RESULT: FAIL" : "RESULT: OK");
    return fails;
}
