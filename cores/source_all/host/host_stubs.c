/* Для хост-сборок: вместо jx_libc.c (он заменяет libc и на ПК не нужен) */
#include <stddef.h>
void jx_libc_init(void *m, size_t s) { (void)m; (void)s; }
size_t jx_libc_peak(void) { return 0; } size_t jx_libc_used(void) { return 0; } size_t jx_libc_size(void) { return 0; }
