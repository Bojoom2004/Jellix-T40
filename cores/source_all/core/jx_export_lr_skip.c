/* Экспорт ядра для загрузчика Actions: _init/_fini и .dlsym/.dlstr (ядро + настройки + SRAM). */
#include <ucos/dlfcn.h>
#include <stddef.h>
typedef struct jx_core_api jx_core_api;
extern const jx_core_api *jx_core_get_api(void);
extern int jx_core_option_count(void); extern const void *jx_core_option_get(int); extern int jx_core_option_set(const char *, const char *);
extern int jx_core_frame_new(void);
extern void jx_core_skip_next(int);
extern size_t jx_core_sram_size(void); extern void *jx_core_sram_data(void);
__attribute__((section(".init"), used)) void _init(void) { }
__attribute__((section(".fini"), used)) void _fini(void) { }
DL_EXPORT_SYMBOL(jx_core_get_api)
DL_EXPORT_SYMBOL(jx_core_option_count)
DL_EXPORT_SYMBOL(jx_core_option_get)
DL_EXPORT_SYMBOL(jx_core_option_set)
DL_EXPORT_SYMBOL(jx_core_frame_new)
DL_EXPORT_SYMBOL(jx_core_sram_size)
DL_EXPORT_SYMBOL(jx_core_sram_data)
DL_EXPORT_SYMBOL(jx_core_skip_next)
