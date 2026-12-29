/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#ifndef XFONT_AXES_H
#define XFONT_AXES_H
#include "xfont_hb.h"
#ifdef __cplusplus
extern "C" {
#endif

enum { XF_MAX_AXES=32 };
typedef struct {
    uint32_t tag;
    FT_Fixed minimum, normal, maximum;
} XF_Axis;
typedef struct {
    unsigned count;
    XF_Axis axis[XF_MAX_AXES];
} XF_Axes;

/* Fixed coordinates in the font's own axis order are also a cache key. */
FT_Error xf_ft_axes(FT_Face, XF_Axes *);
void xf_design_default(const XF_Axes *, FT_Fixed *);
bool xf_design_set(const XF_Axes *, FT_Fixed *, uint32_t tag, float value);
FT_Error xf_ft_design(FT_Face, const XF_Axes *, FT_Fixed *);

#ifdef __cplusplus
}
#endif
#endif
