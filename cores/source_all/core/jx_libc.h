#ifndef JX_LIBC_H
#define JX_LIBC_H
#include <stddef.h>
void jx_libc_init(void *mem, size_t size);
size_t jx_libc_peak(void); size_t jx_libc_used(void); size_t jx_libc_size(void);
#endif
