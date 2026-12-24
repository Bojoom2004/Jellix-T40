/* Дерево настроек (раздел 7 спецификации): вкладки, переключатели, списки значений,
 * ползунки. Значения лежат прямо в jx_cfg (поля uint8_t). Данные в таблицах, код общий. */
#ifndef JX_SETTINGS_H
#define JX_SETTINGS_H
#include "jx.h"
#include "jx_ui.h"

enum { JXS_SUB=0, JXS_TOGGLE, JXS_CHOICE, JXS_SLIDER, JXS_ACTION };
enum { JXS_ACT_NONE=0, JXS_ACT_REMAP_DEFAULT, JXS_ACT_APPS, JXS_ACT_PROFILES, JXS_ACT_ABOUT, JXS_ACT_DUMP, JXS_ACT_USBDISK };
enum { JXS_EV_UP, JXS_EV_DOWN, JXS_EV_LEFT, JXS_EV_RIGHT, JXS_EV_A, JXS_EV_B };
enum { JXS_RES_NONE=0, JXS_RES_CHANGED, JXS_RES_ACTION, JXS_RES_EXIT };

typedef struct jxs_node {
    const char *label[2];                       /* [0] русский, [1] english */
    uint8_t type;
    uint16_t off;                               /* смещение поля uint8_t в jx_cfg (TOGGLE/CHOICE/SLIDER) */
    uint8_t min, max, step;                     /* для SLIDER/CHOICE */
    const char *const *choices[2];              /* подписи значений (CHOICE) по языкам */
    const struct jxs_node *kids; uint8_t nkids; /* для SUB */
    uint8_t action;                             /* для ACTION */
} jxs_node;

#define JXS_MAX_DEPTH 4
typedef struct {
    const jxs_node *list[JXS_MAX_DEPTH]; uint8_t n[JXS_MAX_DEPTH];
    const char *title[JXS_MAX_DEPTH][2];
    jx_list_state ls[JXS_MAX_DEPTH];
    int depth;
    uint16_t changed_off;                       /* поле, изменённое последним (для применения громкости и т.п.) */
    uint8_t  action;                            /* код действия после JXS_RES_ACTION */
} jxs_state;

void jxs_init(jxs_state *st);
/* Обработка кнопки. Возвращает JXS_RES_*: CHANGED — поле cfg изменено (смотри changed_off),
 * ACTION — нужно открыть отдельный экран (st->action), EXIT — B на верхнем уровне. */
int  jxs_input(jxs_state *st, jx_cfg *cfg, int ev);
void jxs_draw(jx_fb *fb, const jx_ui_res *r, const jxs_state *st, const jx_cfg *cfg);
/* Самопроверка таблиц: число ошибочных узлов (поле вне jx_cfg, заводское значение вне диапазона,
 * нет подписей значений, пустое имя). Для тестов и режима разработчика. */
int  jxs_check_tree(const jx_cfg *defaults);
const jxs_node *jxs_selected(const jxs_state *st);
#endif
