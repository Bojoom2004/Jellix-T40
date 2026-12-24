/* Freestanding mem* helpers for Actions .so plugins (no libc symbols resolved at dlopen). */
#include <stddef.h>
void *jx_memcpy(void *d, const void *s, size_t n) {
    unsigned char *a = d; const unsigned char *b = s;
    if ((((size_t)a | (size_t)b) & 3) == 0) {   /* оба выровнены по 4: копируем словами, по 16 байт за круг */
        unsigned int *wa = (unsigned int *)a; const unsigned int *wb = (const unsigned int *)b;
        while (n >= 16) { unsigned int t0 = wb[0], t1 = wb[1], t2 = wb[2], t3 = wb[3]; wa[0] = t0; wa[1] = t1; wa[2] = t2; wa[3] = t3; wa += 4; wb += 4; n -= 16; }
        while (n >= 4) { *wa++ = *wb++; n -= 4; }
        a = (unsigned char *)wa; b = (const unsigned char *)wb;
    }
    while (n--) *a++ = *b++;
    return d;
}
void *jx_memmove(void *d, const void *s, size_t n) {
    unsigned char *a = d; const unsigned char *b = s;
    if (a < b) { return jx_memcpy(d, s, n); }   /* вперёд безопасно: слово читается раньше, чем пишется то же место */
    a += n; b += n; while (n--) *--a = *--b;
    return d;
}
void *jx_memset(void *d, int c, size_t n) {
    unsigned char *a = d; unsigned char v = (unsigned char)c;
    while (n && ((size_t)a & 3)) { *a++ = v; n--; }
    if (n >= 4) {
        unsigned int w = v; unsigned int *wa = (unsigned int *)a; w |= w << 8; w |= w << 16;
        while (n >= 16) { wa[0] = w; wa[1] = w; wa[2] = w; wa[3] = w; wa += 4; n -= 16; }
        while (n >= 4) { *wa++ = w; n -= 4; }
        a = (unsigned char *)wa;
    }
    while (n--) *a++ = v;
    return d;
}
int jx_memcmp(const void *x, const void *y, size_t n) { const unsigned char *a = x, *b = y; while (n--) { if (*a != *b) return *a - *b; a++; b++; } return 0; }

/* GCC 3.4 при -O2 может сам вставить вызов memcpy/memset/memmove (копирование больших структур, инициализация массивов),
 * даже при -fno-builtin. Тогда валидатор (tools/validate_so.py) покажет импорт memcpy/memset. Лечение: сборка с
 * -D JX_MEMFN_ALIASES (build_core.sh включает его по умолчанию; JX_ALIASES=0 — выключить), символы определяются здесь же через asm-метки
 * (макросы -Dmemcpy=jx_memcpy на asm-метки в кавычках не действуют). */
#ifdef JX_MEMFN_ALIASES
void *jx_alias_memcpy(void *d, const void *s, size_t n) __asm__("memcpy");
void *jx_alias_memset(void *d, int c, size_t n) __asm__("memset");
void *jx_alias_memmove(void *d, const void *s, size_t n) __asm__("memmove");
int jx_alias_memcmp(const void *x, const void *y, size_t n) __asm__("memcmp");
void *jx_alias_memcpy(void *d, const void *s, size_t n) { return jx_memcpy(d, s, n); }
void *jx_alias_memset(void *d, int c, size_t n) { return jx_memset(d, c, n); }
void *jx_alias_memmove(void *d, const void *s, size_t n) { return jx_memmove(d, s, n); }
int jx_alias_memcmp(const void *x, const void *y, size_t n) { return jx_memcmp(x, y, n); }
#endif

/* Native cores without explicit frame-generation tracking always expose a fresh frame after run_frame(). */
__attribute__((weak)) int jx_core_frame_new(void) { return 1; }
