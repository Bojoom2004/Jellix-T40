/* Расширение ABI v1: настройки ядра (необязательные экспорты). См. SETTINGS_RU.md */
#ifndef JX_OPTS_H
#define JX_OPTS_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { const char *key, *desc, *values, *current; } jx_option;   /* values = "a|b|c" */
int  jx_core_option_count(void);
const jx_option *jx_core_option_get(int index);
int  jx_core_option_set(const char *key, const char *value);               /* 0 = принято, -1 = неизвестный ключ/значение */
/* Необязательное расширение: батарейная SRAM (сейв игры). Хост вызывает после load() и сам сохраняет/восстанавливает. */
size_t jx_core_sram_size(void);
void  *jx_core_sram_data(void);
#ifdef __cplusplus
}
#endif
#endif
