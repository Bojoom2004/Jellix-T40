/* Jellix DS dual-screen presentation policy.
 * No emulation code is included here; this module selects existing RGB565
 * DS screen buffers for presentation and optionally composes both screens.
 */
#ifndef JX_DS_VIDEO_H
#define JX_DS_VIDEO_H
#include <stdint.h>
#include <stddef.h>

#define JX_DS_SCREEN_W 256
#define JX_DS_SCREEN_H 192
#define JX_DS_DUAL_H (JX_DS_SCREEN_H * 2)

typedef enum {
    JX_DS_VIEW_MAIN = 0,       /* Main screen only; zero composition work. */
    JX_DS_VIEW_DUAL = 1,       /* Main then touch screen, vertical stack. */
    JX_DS_VIEW_TOUCH = 2       /* Touch screen only; zero composition work. */
} jx_ds_view;

typedef struct {
    const uint16_t *main_px;
    const uint16_t *touch_px;
    int main_stride;           /* Pixels, >= 256. */
    int touch_stride;          /* Pixels, >= 256. */
} jx_ds_frames;

typedef struct {
    const uint16_t *pixels;
    int width, height, stride; /* Pixels. In dual mode stride is 256. */
} jx_ds_video;

/* Toggle between main-only and dual on a rising edge of toggle_button.
 * Call once per emulated frame. Returns 1 if the view changed. */
int jx_ds_view_toggle(jx_ds_view *view, uint16_t buttons,
                      uint16_t toggle_button, uint16_t *previous_buttons);

/* Selects a source frame without copying in single-screen modes. Dual mode
 * requires caller-owned 256*384 RGB565 output (196608 bytes). Returns 0 on
 * success, -1 for invalid arguments. */
int jx_ds_video_select(const jx_ds_frames *frames, jx_ds_view view,
                       uint16_t *dual_out, size_t dual_capacity_pixels,
                       jx_ds_video *out);

#endif
