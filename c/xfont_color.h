/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#ifndef XFONT_COLOR_H
#define XFONT_COLOR_H
#include "xfont_hb.h"

/* Bitmap-only SFNTs can omit the scalable FT metrics. Use the design metrics
 * for text layout and the closest larger strike for paint. */
static inline bool xf_fixed_color(FT_Face f) {
    return f && FT_HAS_COLOR(f) && !FT_IS_SCALABLE(f) && f->num_fixed_sizes>0;
}
#ifdef XF_OTSVG
bool xf_ft_has_svg(FT_Face);
#elif defined(FT_HAS_SVG)
static inline bool xf_ft_has_svg(FT_Face f) { return FT_HAS_SVG(f); }
#else
static inline bool xf_ft_has_svg(FT_Face f) { (void)f; return false; }
#endif
static inline bool xf_ft_uses_foreground(FT_Face f) {
    return (FT_HAS_COLOR(f) && !xf_fixed_color(f)) || xf_ft_has_svg(f);
}
typedef struct { int em, ascent, descent, height; } XF_DesignMetrics;
XF_DesignMetrics xf_ft_line_units(FT_Face);
FT_Error xf_ft_size(FT_Face, int32_t size26);
void xf_hb_fixed_size(hb_font_t *, int32_t size26);
/* The resulting slot is either A8 or premultiplied BGRA. foreground is
 * opaque 0xRRGGBB, for CPAL's foreground entry. Apply opacity at blend time. */
FT_Error xf_ft_paint(FT_Face, uint32_t id, int32_t size26, bool bold,
                     uint16_t palette, uint32_t foreground);
FT_Error xf_ft_paint_font(FT_Face, hb_font_t *, uint32_t id, int32_t size26, bool bold,
                          uint16_t palette, uint32_t foreground);
#endif
