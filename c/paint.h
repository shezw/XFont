/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#ifndef XFONT_PAINT_H
#define XFONT_PAINT_H
#include "xfont_color.h"

/* Check before asking a renderer to allocate a glyph's intermediate surfaces. */
static inline bool xf_paint_bounds(unsigned width, unsigned height) {
    return width && height && width<=4096 && height<=4096 && width*height<=4194304;
}
FT_Error xf_paint_buffer(FT_Face, uint32_t id, int left, int top, unsigned width, unsigned height);
FT_Error xf_colrv1(FT_Face, hb_font_t *, uint32_t id, int32_t size26,
                   uint16_t palette, uint32_t foreground);
FT_Error xf_otsvg(FT_Face, hb_font_t *, uint32_t id, int32_t size26, uint32_t foreground);
#endif
