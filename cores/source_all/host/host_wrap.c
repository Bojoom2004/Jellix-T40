/* Подсчёт пика кучи ядра на ПК: сборка с -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free. Печать в конце: atexit. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
extern void *__real_malloc(size_t); extern void *__real_calloc(size_t, size_t); extern void *__real_realloc(void *, size_t); extern void __real_free(void *);
static size_t cur, peak;
static void upd(void) { if (cur > peak) peak = cur; }
static void rep(void) { fprintf(stderr, "[heap] peak=%lu bytes\n", (unsigned long)peak); }
static int reg;
void *__wrap_malloc(size_t n) { uint64_t *p = __real_malloc(n + 16); if (!p) return 0; if (!reg) { reg = 1; atexit(rep); } p[0] = n; cur += n; upd(); return p + 2; }
void *__wrap_calloc(size_t a, size_t b) { void *p = __wrap_malloc(a * b); if (p) { size_t i; for (i = 0; i < a * b; i++) ((char *)p)[i] = 0; } return p; }
void __wrap_free(void *p) { if (!p) return; uint64_t *q = (uint64_t *)p - 2; cur -= q[0]; __real_free(q); }
void *__wrap_realloc(void *p, size_t n) { void *r = __wrap_malloc(n); if (p && r) { uint64_t *q = (uint64_t *)p - 2; size_t m = q[0] < n ? q[0] : n, i; for (i = 0; i < m; i++) ((char *)r)[i] = ((char *)p)[i]; __wrap_free(p); } return r; }
