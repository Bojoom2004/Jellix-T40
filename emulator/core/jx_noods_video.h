/* NooDS framebuffer -> Jellix RGB565 bridge.
 * NooDS stores R/G/B as 6-bit channels in bits 0..5/6..11/12..17.
 * Jellix RGB565 uses R in bits 11..15, G in 5..10, B in 0..4.
 * This is a pixel-format adapter only; it does not emulate DS hardware.
 */
#ifndef JX_NOODS_VIDEO_H
#define JX_NOODS_VIDEO_H
#include <stddef.h>
#include <stdint.h>
#include "jx_ds_video.h"

/* Convert one NooDS 256x192 framebuffer into contiguous Jellix RGB565.
 * Source stride is measured in uint32_t pixels, destination capacity in pixels.
 * Returns 0 on success, -1 for invalid arguments/capacity.
 */
int jx_noods_convert_screen(const uint32_t *src, int src_stride,
                            uint16_t *dst, size_t dst_capacity_pixels);

/* Convert both NooDS screens and select the requested Jellix view.
 * main_rgb565/touch_rgb565 each need 256*192 pixels. dual_out is needed only
 * for JX_DS_VIEW_DUAL and then needs 256*384 pixels. */
int jx_noods_video_frame(const uint32_t *main_src, int main_stride,
                         const uint32_t *touch_src, int touch_stride,
                         uint16_t *main_rgb565, size_t main_capacity_pixels,
                         uint16_t *touch_rgb565, size_t touch_capacity_pixels,
                         jx_ds_view view, uint16_t *dual_out,
                         size_t dual_capacity_pixels, jx_ds_video *out);
#endif
