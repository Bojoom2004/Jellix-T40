/* Ядро Game Boy (DMG) для Jellix: обёртка над Peanut-GB (MIT), реализует core/jx_core.h.
 *
 * Что умеет:  DMG-игры (MBC0/1/2/3/5), кадр RGB565 160x144, кнопки из маски JX_*, состояния
 *             (save/load), доступ к батарейной памяти (SRAM) для файла .sav.
 * Чего нет:   звука (audio_rate = 0, audio() возвращает 0 пар), режима Game Boy Color
 *             (игры только для CGB отклоняются при load), реального времени для RTC в MBC3,
 *             link-кабеля (кроме отладочной функции jx_core_gb_set_serial).
 * Память:     без malloc. Всё (контекст эмулятора, кадр, SRAM) лежит в области, которую выдаёт
 *             лаунчер: info()->mem_needed байт, выравнивание любое.
 * Ошибки эмуляции: недопустимый опкод в игре не роняет программу, а останавливает ядро
 *             (run_frame перестаёт двигать игру, в журнал уходит сообщение) до reset()/load().
 */
#ifndef JX_CORE_GB_H
#define JX_CORE_GB_H
#include "jx_core.h"

#define JX_GB_W 160
#define JX_GB_H 144
#define JX_GB_MAX_ROM       (8u * 1024u * 1024u)   /* максимум для DMG-картриджей */
#define JX_GB_MAX_CART_RAM  0x20000u               /* 128 КиБ */

/* Таблица функций этого ядра. */
const jx_core_api *jx_core_gb_get_api(void);

/* Единственный экспортируемый символ ядра включается только при сборке отдельной .so
 * (-DJX_CORE_BUILD_SO), чтобы несколько ядер можно было слинковать в одну тестовую программу. */
#ifdef JX_CORE_BUILD_SO
const jx_core_api *jx_core_get_api(void);
#endif

/* Батарейная память картриджа (то, что игра считает сохранением). 0 = успех и указатель внутри
 * рабочей области ядра (живёт до unload/следующего load); -1 = ядро не загружено.
 * *n может быть 0, если у картриджа нет RAM. */
int jx_core_gb_sram(uint8_t **p, size_t *n);
/* Загрузить содержимое .sav в SRAM (вызывать после load, до первого run_frame). Если n больше
 * размера SRAM картриджа, возвращает -1 и ничего не меняет; если меньше, остаток обнуляется. */
int jx_core_gb_load_sram(const uint8_t *buf, size_t n);

/* Палитра оттенков серого DMG, от светлого к тёмному, RGB565. NULL = вернуть стандартную. */
void jx_core_gb_set_palette(const uint16_t pal[4]);

/* Отладка: байты, которые игра отправляет в последовательный порт (так тестовые ROM blargg
 * печатают «Passed»). Вызывать до load. NULL = выключить. */
void jx_core_gb_set_serial(void (*tx)(uint8_t byte));
#endif
