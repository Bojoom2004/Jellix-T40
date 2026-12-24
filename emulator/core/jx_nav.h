/* Страницы главного экрана и список «Продолжить».
 * Страницы: не более 3 пользовательских (приложения / эмуляторы и игры / настройки) + одна
 * фиксированная последняя страница «Добавить приложение», которую нельзя удалить.
 * «Продолжить»: последние запущенные игры (MRU), до JX_RECENT_MAX, хранятся как id из каталога. */
#ifndef JX_NAV_H
#define JX_NAV_H
#include "jx_ui.h"
#include <stdint.h>
#include <stddef.h>

enum { JX_PAGE_APPS=0, JX_PAGE_GAMES=1, JX_PAGE_SETTINGS=2, JX_PAGE_ADD=3 };
#define JX_PAGES_MAX 3

typedef struct { uint8_t kind[JX_PAGES_MAX]; uint8_t n; uint8_t cur; } jx_pages;

void jx_pages_init(jx_pages *p);                 /* по умолчанию: игры, приложения, настройки */
int  jx_pages_total(const jx_pages *p);          /* n + 1 (страница «Добавить») */
int  jx_pages_kind(const jx_pages *p, int idx);  /* JX_PAGE_* ; idx==n -> JX_PAGE_ADD ; иначе -1 */
int  jx_pages_next(jx_pages *p);                 /* с зацикливанием; возвращает новую cur */
int  jx_pages_prev(jx_pages *p);
int  jx_pages_add(jx_pages *p, int kind);        /* 0 ok; -1 лимит / дубль / неверный вид */
int  jx_pages_remove(jx_pages *p, int idx);      /* 0 ok; -1 нельзя (страница «Добавить», последняя оставшаяся, мусор) */
int  jx_pages_encode(const jx_pages *p, uint8_t *buf, size_t cap);   /* байт n+... ; возвращает длину или 0 */
int  jx_pages_decode(jx_pages *p, const uint8_t *buf, size_t n);     /* строгая проверка; при ошибке — по умолчанию, -1 */

#define JX_RECENT_MAX 8
typedef struct { uint32_t id[JX_RECENT_MAX]; uint8_t n; } jx_recent;
void jx_recent_init(jx_recent *r);
void jx_recent_touch(jx_recent *r, uint32_t id);   /* в начало; дубликаты убираются; старейший вытесняется */
int  jx_recent_remove(jx_recent *r, uint32_t id);  /* 1 если был */
/* формат: u8 n, n * u32 LE. decode: n<=MAX, длина точная, id!=0, без дублей; иначе -1 и пусто */
int  jx_recent_encode(const jx_recent *r, uint8_t *buf, size_t cap);
int  jx_recent_decode(jx_recent *r, const uint8_t *buf, size_t n);

typedef struct { const char *title; const uint16_t *thumb; int tw, th; } jx_cont_item;
typedef struct { jx_cont_item item[JX_RECENT_MAX]; int count; int sel; int lang; } jx_cont_view;
int  jx_cont_move(const jx_cont_view *v, int sel, int dx, int dy);  /* сетка 4x2, пропускает пустые, не выходит за count */
void jx_cont_draw(jx_fb *fb, const jx_ui_res *r, const jx_cont_view *v);
#endif
