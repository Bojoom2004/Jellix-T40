/* Конечный автомат лаунчера: главный экран, список, «Продолжить», регулировка яркости/громкости.
 * Чистая логика без рисования и ввода-вывода: вызывающий подаёт события кнопок и получает действие. */
#ifndef JX_LAUNCHER_H
#define JX_LAUNCHER_H
#include "jx_nav.h"
#include "jx_home.h"
#include "jx.h"

enum { JXL_HOME=0, JXL_LIST, JXL_CONT, JXL_ADJUST };
enum { JXL_EV_UP=0, JXL_EV_DOWN, JXL_EV_LEFT, JXL_EV_RIGHT, JXL_EV_A, JXL_EV_B, JXL_EV_L, JXL_EV_R, JXL_EV_X };
enum { JXL_ACT_NONE=0,
       JXL_ACT_OPEN_LIST,    /* a = индекс плитки на странице: загрузить список и вызвать jxl_set_list(count) */
       JXL_ACT_OPEN_SETTINGS,/* открыть настройки (страница «Настройки»)*/
       JXL_ACT_ADD_APP,      /* страница «Добавить приложение» */
       JXL_ACT_LAUNCH,       /* a = индекс в текущем списке */
       JXL_ACT_LAUNCH_RECENT,/* a = индекс в «Продолжить» */
       JXL_ACT_CFG_CHANGED,  /* изменены яркость/громкость (применить и сохранить) */
       JXL_ACT_TOGGLE_FAV,   /* a = индекс в списке */
       JXL_ACT_REDRAW };     /* ничего внешнего, но экран изменился */
typedef struct { int kind, a; } jxl_action;

enum { JXL_ADJ_BRIGHT=0, JXL_ADJ_VOLUME=1 };
typedef struct {
    int state, ret;               /* ret — куда вернуться из ADJUST */
    jx_pages pages;
    int tile_sel[JX_PAGES_MAX];   /* выбор на каждой странице */
    int tile_count[JX_PAGES_MAX]; /* сколько плиток на странице (задаёт вызывающий) */
    jx_list_state list; int list_count;
    int cont_sel, cont_count;
    int adj_kind;
} jx_launcher;

void jxl_init(jx_launcher *L);
void jxl_set_tiles(jx_launcher *L, int page, int count);
void jxl_set_list(jx_launcher *L, int count);
void jxl_set_cont(jx_launcher *L, int count);
jxl_action jxl_input(jx_launcher *L, jx_cfg *cfg, int ev);
void jxl_adjust_draw(jx_fb *fb, const jx_ui_res *r, const jx_launcher *L, const jx_cfg *cfg);
#endif
