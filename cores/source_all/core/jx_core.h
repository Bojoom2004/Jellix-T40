/* Интерфейс ядра эмулятора/движка (jx_core). Ядро — отдельная библиотека (на устройстве .so
 * из SD), лаунчер вызывает её через таблицу функций. Без malloc: память выдаёт лаунчер.
 * Кнопки — маска JX_* из jx.h (то, что уже прошло ремап и турбо). Экран — RGB565. */
#ifndef JX_CORE_H
#define JX_CORE_H
#include <stdint.h>
#include <stddef.h>

#define JX_CORE_API_VERSION 1

typedef struct {
    const char *name;          /* "Game Boy" */
    const char *extensions;    /* "gb|gbc" без точки, через | */
    uint16_t max_w, max_h;     /* максимальный размер кадра */
    uint16_t fps;              /* целевая частота кадров (60, 50 ...) */
    uint32_t audio_rate;       /* Гц, например 32000; 0 = без звука */
    size_t   mem_needed;       /* сколько байт нужно ядру под init (без ROM) */
} jx_core_info;

typedef struct {
    void (*log)(int level, const char *msg);   /* уровни как в jx_log.h */
} jx_core_env;

typedef struct {
    uint32_t api_version;      /* = JX_CORE_API_VERSION */
    const jx_core_info *(*info)(void);
    /* mem/mem_size: рабочая память от лаунчера, не меньше info()->mem_needed. 0 = успех */
    int  (*init)(const jx_core_env *env, void *mem, size_t mem_size);
    /* ROM остаётся доступной (указатель живёт до unload). 0 = успех */
    int  (*load)(const uint8_t *rom, size_t size, const char *path);
    void (*reset)(void);
    /* Один кадр эмуляции с текущими кнопками. */
    void (*run_frame)(uint16_t buttons);
    /* Кадр после run_frame: указатель на RGB565, размеры и шаг строки в пикселях. */
    const uint16_t *(*video)(int *w, int *h, int *stride);
    /* Звук, накопленный за кадр: интерливированный стерео int16, возвращает число пар. */
    size_t (*audio)(int16_t *out, size_t max_pairs);
    /* Состояния. save_size()==0, если ядро их не умеет. save: 0 = успех. */
    size_t (*state_size)(void);
    int  (*state_save)(uint8_t *buf, size_t cap);
    int  (*state_load)(const uint8_t *buf, size_t size);
    void (*unload)(void);
} jx_core_api;

/* Единственный экспортируемый символ ядра. */
#ifdef __cplusplus
extern "C" {
#endif
const jx_core_api *jx_core_get_api(void);
#ifdef __cplusplus
}
#endif
#endif
