/* Экраны «Сохранить» / «Загрузить»: сетка 4x2 — автосохранение и 7 слотов с миниатюрами. */
#ifndef JX_SLOTS_H
#define JX_SLOTS_H
#include "jx_ui.h"
#define JX_SLOT_COUNT 8             /* слот 0 = автосохранение */
enum { JX_SLOTS_LOAD=0, JX_SLOTS_SAVE=1 };
typedef struct { const uint16_t *thumb; int tw, th; uint8_t used; } jx_slot;
typedef struct {
    jx_slot slot[JX_SLOT_COUNT];
    int sel;                        /* 0..7 */
    int mode;                       /* JX_SLOTS_LOAD / JX_SLOTS_SAVE */
    int lang;                       /* 0 ru, 1 en */
} jx_slots_view;
/* Перемещение по сетке с упором в края. */
int  jx_slots_move(int sel, int dx, int dy);
/* Можно ли подтвердить выбранный слот: загрузка — только занятый; сохранение — любой,
 * кроме автосохранения (его пишет только система). */
int  jx_slots_can_pick(const jx_slots_view *v);
void jx_slots_draw(jx_fb *fb, const jx_ui_res *r, const jx_slots_view *v);
#endif
