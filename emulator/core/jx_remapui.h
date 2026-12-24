/* Экран переназначения кнопок для игры/консоли: строки «физическая кнопка -> игровая»,
 * турбо, диалог конфликта «кнопка занята — поменять местами?». */
#ifndef JX_REMAPUI_H
#define JX_REMAPUI_H
#include "jx.h"
#include "jx_ui.h"
enum { JXR_EV_UP, JXR_EV_DOWN, JXR_EV_LEFT, JXR_EV_RIGHT, JXR_EV_A, JXR_EV_B, JXR_EV_TURBO, JXR_EV_RESET };
enum { JXR_RES_NONE=0, JXR_RES_CHANGED, JXR_RES_EXIT };
typedef struct {
    jx_list_state ls;
    int conflict;                   /* 1 = показан диалог конфликта */
    uint8_t pend_phys, pend_game;   /* что хотели назначить */
    uint16_t avail;                 /* маска игровых кнопок, существующих у этой консоли */
    int lang;
} jxr_state;
void jxr_init(jxr_state *s, uint16_t avail_game_buttons, int lang);
/* ЛЕВО/ПРАВО — выбрать игровую кнопку (по кругу, с «нет»); A в диалоге — поменять местами, B — отмена;
 * TURBO — турбо для игровой кнопки в строке; RESET — вернуть как есть; B вне диалога — выход. */
int  jxr_input(jxr_state *s, jx_remap *rm, int ev);
void jxr_draw(jx_fb *fb, const jx_ui_res *r, const jxr_state *s, const jx_remap *rm);
const char *jxr_button_name(int btn, int lang);
#endif
