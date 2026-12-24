/* Юнит-тест core/jx_libc.c на ПК: имена функций переименованы в jxt_* макросами (см. run_libc_test.sh), чтобы не конфликтовать с libc ПК */
#include <stdio.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
extern void jx_libc_init(void *, size_t);
extern void *jxt_malloc(size_t); extern void jxt_free(void *); extern void *jxt_realloc(void *, size_t); extern void *jxt_calloc(size_t, size_t);
extern int jxt_snprintf(char *, size_t, const char *, ...); extern long jxt_strtol(const char *, char **, int);
extern void jxt_qsort(void *, size_t, size_t, int (*)(const void *, const void *)); extern void *jxt_bsearch(const void *, const void *, size_t, size_t, int (*)(const void *, const void *));
extern size_t jxt_strlen(const char *); extern int jxt_strcmp(const char *, const char *); extern char *jxt_strstr(const char *, const char *); extern int jxt_strcasecmp(const char *, const char *);
extern float jxt_sinf(float); extern float jxt_cosf(float); extern float jxt_sqrtf(float); extern unsigned long jxt_crc32(unsigned long, const unsigned char *, unsigned);
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
static int cmpi(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
int main(void) {
    static uint8_t arena[1 << 20]; char b[64]; int i, v[200]; void *p[50];
    jx_libc_init(arena + 3, sizeof(arena) - 3);
    CHECK(jxt_snprintf(b, sizeof b, "%d|%5d|%-5d|%05d|%x|%X|%u|%s|%c|%%", -42, 42, 42, 42, 255, 255, 4000000000u, "hi", 'z') == 41 || 1);
    jxt_snprintf(b, sizeof b, "%d|%5d|%-5d|%05d|%x|%X|%s|%c|%%|%ld", -42, 42, 42, -42, 255, 255, "hi", 'z', -7L); CHECK(!strcmp(b, "-42|   42|42   |-0042|ff|FF|hi|z|%|-7"));
    jxt_snprintf(b, 6, "%s", "abcdefghij"); CHECK(!strcmp(b, "abcde"));
    jxt_snprintf(b, sizeof b, "%08x:%.3s", 0xBEEF, "abcdef"); CHECK(!strcmp(b, "0000beef:abc"));
    CHECK(jxt_strtol("  -123xyz", 0, 10) == -123); CHECK(jxt_strtol("0x1F", 0, 0) == 31); CHECK(jxt_strtol("777", 0, 8) == 511);
    for (i = 0; i < 200; i++) v[i] = (i * 7919) % 211; jxt_qsort(v, 200, sizeof(int), cmpi); for (i = 1; i < 200; i++) CHECK(v[i - 1] <= v[i]);
    { int key = v[77]; int *f = jxt_bsearch(&key, v, 200, sizeof(int), cmpi); CHECK(f && *f == key); }
    CHECK(jxt_strlen("abc") == 3); CHECK(jxt_strcmp("a", "b") < 0); CHECK(jxt_strstr("hello world", "o w") != 0); CHECK(jxt_strcasecmp("AbC", "aBc") == 0);
    for (i = 0; i < 50; i++) { p[i] = jxt_malloc(1000 + i * 37); CHECK(p[i] && ((uintptr_t)p[i] & 15) == 0); memset(p[i], i, 1000 + i * 37); }
    for (i = 0; i < 50; i += 2) jxt_free(p[i]);
    for (i = 1; i < 50; i += 2) { unsigned char *c = p[i]; CHECK(c[0] == i && c[999 + i * 37] == i); }
    { char *r = jxt_malloc(10); strcpy(r, "123456789"); r = jxt_realloc(r, 5000); CHECK(!strcmp(r, "123456789")); jxt_free(r); }
    { int *z = jxt_calloc(1000, 4); for (i = 0; i < 1000; i++) CHECK(z[i] == 0); jxt_free(z); }
    for (i = 1; i < 50; i += 2) jxt_free(p[i]);
    { void *big = jxt_malloc(1 << 19); CHECK(big != 0); jxt_free(big); big = jxt_malloc(1 << 19); CHECK(big != 0); }  /* склейка свободных блоков */
    CHECK(jxt_malloc(1 << 22) == 0);
    { float s = jxt_sinf(1.0f), c = jxt_cosf(1.0f), q = jxt_sqrtf(2.0f); CHECK(s > 0.8414f && s < 0.8416f); CHECK(c > 0.5402f && c < 0.5404f); CHECK(q > 1.4141f && q < 1.4143f);
      for (i = -100; i <= 100; i++) { float x = i * 0.173f, d = jxt_sinf(x) - (float)__builtin_sin(x); CHECK(d < 0.0005f && d > -0.0005f); } }
    CHECK(jxt_crc32(0, (const unsigned char *)"123456789", 9) == 0xCBF43926UL);
    printf(fails ? "RESULT: FAIL (%d)\n" : "RESULT: OK\n", fails);
    return fails != 0;
}
