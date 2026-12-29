/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "xfont_axes.h"
#include FT_MULTIPLE_MASTERS_H
#include <math.h>

FT_Error xf_ft_axes(FT_Face f, XF_Axes *axes) {
    if (!f || !axes) return FT_Err_Invalid_Argument;
    axes->count=0;
    if (!FT_HAS_MULTIPLE_MASTERS(f)) return 0;
    FT_MM_Var *data=NULL;
    FT_Error error=FT_Get_MM_Var(f,&data);
    if (error) return error;
    if (data->num_axis>XF_MAX_AXES) error=FT_Err_Array_Too_Large;
    else {
        for (unsigned i=0;i<data->num_axis;i++) {
            FT_Var_Axis a=data->axis[i];
            axes->axis[i]=(XF_Axis){(uint32_t)a.tag,a.minimum,a.def,a.maximum};
        }
        axes->count=data->num_axis;
    }
    FT_Done_MM_Var(f->glyph->library,data);
    return error;
}

void xf_design_default(const XF_Axes *axes, FT_Fixed *coords) {
    for (unsigned i=0;i<axes->count;i++) coords[i]=axes->axis[i].normal;
}

bool xf_design_set(const XF_Axes *axes, FT_Fixed *coords, uint32_t tag, float value) {
    if (!isfinite(value)) return false;
    for (unsigned i=0;i<axes->count;i++) {
        const XF_Axis *a=&axes->axis[i];
        if (a->tag!=tag) continue;
        double v=(double)value*65536.0;
        coords[i]=v<=a->minimum?a->minimum:v>=a->maximum?a->maximum:(FT_Fixed)(v+(v<0?-0.5:0.5));
        return true;
    }
    return false;
}

FT_Error xf_ft_design(FT_Face face, const XF_Axes *axes, FT_Fixed *coords) {
    if (!face || !axes || (axes->count && !coords)) return FT_Err_Invalid_Argument;
    return axes->count?FT_Set_Var_Design_Coordinates(face,axes->count,coords):0;
}
