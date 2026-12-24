/* Хост-тест ядра jx_core_gbc.c (ПК, не прошивка). Использование:
 *   host_test_gbc ROM FRAMES [--ppm N] [--serial] [--state] [--bench] [--keys START:10-12]
 * Печатает: CRC кадра, число ненулевых пикселей, звук; --serial — то, что игра шлёт в serial (blargg: "Passed");
 * --state — проверка save/load (после загрузки состояния ход игры обязан совпасть бит-в-бит); --bench — время/кадр. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../core/jx_core.h"
#include "../core/jx.h"
#include "../core/jx_core_gb.h"
extern const jx_core_api *jx_core_gbc_get_api(void);

static void log_cb(int l, const char *m) { fprintf(stderr, "core[%d]: %s\n", l, m); }
static char sbuf[4096]; static size_t sn;
static void ser(uint8_t b) { if (sn + 1 < sizeof sbuf) sbuf[sn++] = (char)b; }
static uint32_t crc32(const uint8_t *p, size_t n) { uint32_t c = 0xffffffffu; unsigned k; while (n--) { c ^= *p++; for (k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u))); } return ~c; }
static uint32_t frame_crc(const jx_core_api *a) {
    int w, h, s, y; uint32_t c = 0xffffffffu; const uint16_t *fb = a->video(&w, &h, &s);
    for (y = 0; y < h; y++) { const uint8_t *p = (const uint8_t *)(fb + (size_t)y * s); size_t n = (size_t)w * 2; unsigned k; while (n--) { c ^= *p++; for (k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u))); } }
    return ~c;
}
int main(int argc, char **argv) {
    const jx_core_api *a = jx_core_gbc_get_api(); FILE *f; long len; uint8_t *rom, *rom2; void *mem;
    unsigned frames, i, ppm = 0, do_ser = 0, do_state = 0, do_bench = 0; uint16_t keys = 0, kfrom = 0, kto = 0; int16_t au[2048 * 2]; size_t apairs = 0, anz = 0;
    if (argc < 3) { fprintf(stderr, "usage\n"); return 2; }
    frames = (unsigned)strtoul(argv[2], 0, 10);
    for (i = 3; i < (unsigned)argc; i++) {
        if (!strcmp(argv[i], "--ppm")) ppm = (unsigned)strtoul(argv[++i], 0, 10);
        else if (!strcmp(argv[i], "--serial")) do_ser = 1;
        else if (!strcmp(argv[i], "--state")) do_state = 1;
        else if (!strcmp(argv[i], "--bench")) do_bench = 1;
        else if (!strcmp(argv[i], "--start")) { keys = JX_BIT(JX_START); kfrom = (unsigned)strtoul(argv[++i], 0, 10); kto = kfrom + 5; }
    }
    f = fopen(argv[1], "rb"); if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END); len = ftell(f); fseek(f, 0, SEEK_SET);
    /* ROM со сдвигом на 1 байт: проверяем невыровненные обращения (на MIPS это было бы исключение) */
    rom2 = malloc((size_t)len + 8); rom = rom2 + 1; if (fread(rom, 1, (size_t)len, f) != (size_t)len) return 1; fclose(f);
    mem = calloc(1, a->info()->mem_needed + 64);
    if (do_ser) jx_core_gb_set_serial(ser);
    if (a->init(&(jx_core_env){log_cb}, (uint8_t *)mem + 3, a->info()->mem_needed) || a->load(rom, (size_t)len, argv[1])) { fprintf(stderr, "init/load FAILED\n"); return 1; }
    { clock_t t0 = clock(); for (i = 0; i < frames; i++) {
        size_t n; a->run_frame((keys && i >= kfrom && i <= kto) ? keys : 0);
        n = a->audio(au, 2048); apairs += n; { size_t k; for (k = 0; k < n * 2; k++) if (au[k]) anz++; }
        if (ppm && i + 1 == ppm) {
            int w, h, s, x, y; const uint16_t *fb = a->video(&w, &h, &s); FILE *o = fopen("frame.ppm", "wb"); fprintf(o, "P6\n%d %d\n255\n", w, h);
            for (y = 0; y < h; y++) for (x = 0; x < w; x++) { uint16_t q = fb[y * s + x]; fputc(((q >> 11) & 31) * 255 / 31, o); fputc(((q >> 5) & 63) * 255 / 63, o); fputc((q & 31) * 255 / 31, o); }
            fclose(o);
        }
    }
    if (do_bench) { double ms = (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC; printf("bench: %u frames, %.3f ms/frame (host, NOT the console)\n", frames, ms / frames); } }
    { int w, h, s; const uint16_t *fb = a->video(&w, &h, &s); unsigned on = 0, x, y;
      for (y = 0; y < (unsigned)h; y++) for (x = 0; x < (unsigned)w; x++) if (fb[y * s + x] != fb[0]) on++;
      printf("frames=%u %dx%d crc=%08x px_differ_from_first=%u audio_pairs=%zu audio_nonzero=%zu px0=%04x\n", frames, w, h, frame_crc(a), on, apairs, anz, fb[0]); }
    if (do_ser) { sbuf[sn] = 0; printf("serial: [%s]\n", sbuf); }
    if (do_state) {
        size_t sz = a->state_size(); uint8_t *st = malloc(sz), *st2 = malloc(sz), *st3 = malloc(sz); uint32_t c1, c2; int rc;
        rc = a->state_save(st, sz); printf("state size=%zu save rc=%d\n", sz, rc);
        for (i = 0; i < 120; i++) a->run_frame(0);
        c1 = frame_crc(a); a->state_save(st3, sz);
        rc = a->state_load(st, sz); printf("state load rc=%d\n", rc);
        for (i = 0; i < 120; i++) a->run_frame(0);
        c2 = frame_crc(a); a->state_save(st2, sz);
        printf("after +120 frames: frame crc %08x vs %08x, full state %s -> %s\n", c1, c2, memcmp(st2, st3, sz) ? "DIFFERENT" : "IDENTICAL",
               (c1 == c2 && !memcmp(st2, st3, sz)) ? "OK" : "FAIL");
        st[sz / 2] ^= 0x55; printf("corrupted state load rc=%d (ожидается -1)\n", a->state_load(st, sz));
        st[sz / 2] ^= 0x55; st[0] = 'X'; printf("bad magic rc=%d (ожидается -1)\n", a->state_load(st, sz)); free(st); free(st2); free(st3);
    }
    a->unload(); return 0;
}
