/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "paint.h"
#include <hb-ot.h>
#include <hb-raster.h>
#include <limits.h>
#include <string.h>
#if !HB_VERSION_ATLEAST(14,2,0)
#error XFONT_COLRV1 requires HarfBuzz Raster 14.2 or newer
#endif

/* Use the OT paint functions even when the shaping font uses hb-ft or the
 * host overrides its advances. Keep the face's table cache and variation. */
FT_Error xf_colrv1(FT_Face ft, hb_font_t *source, uint32_t id, int32_t size26,
                   uint16_t palette, uint32_t foreground) {
    hb_font_t *temp=source?NULL:hb_ft_font_create_referenced(ft);
    if (!source) source=temp;
    hb_face_t *face=hb_font_get_face(source);
    FT_Error error=FT_Err_Unimplemented_Feature;
    hb_font_t *font=NULL;
    hb_raster_paint_t *paint=NULL;
    hb_raster_image_t *image=NULL;
    if (source==hb_font_get_empty()) { error=FT_Err_Out_Of_Memory; goto done; }
    if (!hb_ot_color_glyph_has_paint(face,id)) goto done;
    error=FT_Err_Out_Of_Memory;
    font=hb_font_create(face);
    paint=hb_raster_paint_create_or_fail();
    if (font==hb_font_get_empty() || !paint) goto done;
    hb_ot_font_set_funcs(font);
    hb_font_set_scale(font,size26,size26);
    unsigned axes=0;
    const int *coords=hb_font_get_var_coords_normalized(source,&axes);
    if (axes) hb_font_set_var_coords_normalized(font,coords,axes);
    hb_raster_paint_set_transform(paint,1.f/64,0,0,1.f/64,0,0);
    hb_raster_paint_set_foreground(paint,HB_COLOR(foreground&255,(foreground>>8)&255,
                                                (foreground>>16)&255,255));
    hb_raster_paint_set_palette(paint,palette);
    hb_glyph_extents_t glyph;
    hb_raster_extents_t ext;
    error=FT_Err_Invalid_Glyph_Format;
    if (!hb_font_get_glyph_extents(font,id,&glyph) ||
        !hb_raster_paint_set_glyph_extents(paint,&glyph) ||
        !hb_raster_paint_get_extents(paint,&ext)) goto done;
    if (!xf_paint_bounds(ext.width,ext.height)) { error=FT_Err_Invalid_Pixel_Size; goto done; }
    if (!hb_raster_paint_glyph_or_fail(paint,font,id)) goto done;
    image=hb_raster_paint_render(paint);
    if (!image) { error=FT_Err_Out_Of_Memory; goto done; }
    hb_raster_image_get_extents(image,&ext);
    const uint8_t *p=hb_raster_image_get_buffer(image);
    if (!p || hb_raster_image_get_format(image)!=HB_RASTER_FORMAT_BGRA32 ||
        !xf_paint_bounds(ext.width,ext.height) || ext.stride<4*ext.width ||
        ext.stride>SIZE_MAX/ext.height || ext.y_origin>INT_MAX-(int)ext.height) goto done;
    error=xf_paint_buffer(ft,id,ext.x_origin,ext.y_origin+(int)ext.height,ext.width,ext.height);
    if (!error) {
        FT_Bitmap *b=&ft->glyph->bitmap;
        /* hb-raster starts at the glyph's bottom. Positive FT pitch starts at the top. */
        for (unsigned y=0;y<ext.height;y++)
            memcpy(b->buffer+(size_t)y*b->pitch,p+(size_t)(ext.height-1-y)*ext.stride,ext.width*4);
    }
done:
    if (image) hb_raster_image_destroy(image);
    if (paint) hb_raster_paint_destroy(paint);
    hb_font_destroy(font);
    hb_font_destroy(temp);
    return error;
}
