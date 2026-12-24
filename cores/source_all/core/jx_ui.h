/* Экраны лаунчера, общие ресурсы и палитра. */
#ifndef JX_UI_H
#define JX_UI_H
#include "jx_gfx.h"

/* Палитра, снятая со спрайтов 480x320 */
#define JXC_BG       JX_RGB(6,12,14)
#define JXC_ROW      JX_RGB(38,47,51)
#define JXC_ROW_EDGE JX_RGB(61,68,73)
#define JXC_SEL      JX_RGB(68,116,109)
#define JXC_SEL_EDGE JX_RGB(100,212,176)
#define JXC_PANEL    JX_RGB(32,33,38)
#define JXC_PANEL_E  JX_RGB(64,73,78)
#define JXC_BAR      JX_RGB(12,16,18)
#define JXC_TEXT     JX_RGB(230,236,236)
#define JXC_DIM      JX_RGB(120,130,134)
#define JXC_ACCENT   JX_RGB(92,225,184)

typedef struct {
    const jx_font *f12, *f16;
    const jx_img *btn_a, *btn_b, *btn_x, *btn_y;   /* кружки кнопок (без текста) */
    const jx_img *star, *status_bar, *ico_volume;
} jx_ui_res;

typedef struct { const jx_img *icon; const char *text; } jx_hint;
/* Нижняя панель подсказок кнопок. */
void jx_hints_draw(jx_fb *fb, const jx_ui_res *r, const jx_hint *h, int n);

/* ---------- список игр ---------- */
typedef struct { int sel, top; } jx_list_state;
/* Сдвиг выбора на delta. Возвращает -1/+1, если упёрлись в начало/конец (для перехода
 * к регулировке громкости/яркости), иначе 0. */
int  jx_list_move(jx_list_state *s, int count, int delta, int rows);
/* Переход на страницу вверх/вниз (dir = -1/+1). */
void jx_list_page(jx_list_state *s, int count, int dir, int rows);
/* Прыжок к первой букве: dir=+1 следующая группа, -1 предыдущая. Имена по алфавиту. */
int  jx_list_letter(const char *const *names, int count, int sel, int dir);

typedef struct {
    const char *title;                  /* «Game Boy Advance» */
    const jx_img *icon;                 /* значок консоли */
    const char *const *names; const uint8_t *fav; int count;
    jx_list_state st;
    const uint16_t *thumb; int tw, th;  /* миниатюра последнего сохранения или NULL */
    const char *thumb_caption;          /* «Сохранение 2» */
    const char *no_save_text;           /* «Нет сохранений» */
    int show_thumb;                     /* настройка «показывать скриншоты сохранений» */
    const char *count_text;             /* «57 игр» */
} jx_list_view;
#define JX_LIST_ROWS 8
void jx_list_draw(jx_fb *fb, const jx_ui_res *r, const jx_list_view *v);

/* ---------- меню (пауза и т.п.) ---------- */
typedef struct {
    const char *title; const char *const *labels; int count; int sel;
    uint32_t disabled;                  /* бит i = пункт i недоступен */
} jx_menu;
int  jx_menu_move(jx_menu *m, int delta);          /* пропускает недоступные, без зацикливания */
void jx_menu_draw(jx_fb *fb, const jx_ui_res *r, const jx_menu *m);

/* ---------- индикатор громкости в углу (в игре и в меню) ---------- */
void jx_overlay_volume(jx_fb *fb, const jx_ui_res *r, int level /*0..10*/);
#endif
