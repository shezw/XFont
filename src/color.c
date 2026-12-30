/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "xfont_color.h"
#include <limits.h>
#include FT_BITMAP_H
#include FT_COLOR_H
#include FT_TRUETYPE_TABLES_H
#if defined(XF_COLRV1) || defined(XF_OTSVG)
#include "paint.h"

/* Keep the same borrowed-slot lifetime for every paint backend. Loading the
 * outline clears the previous bitmap and restores the base glyph metrics. */
FT_Error xf_paint_buffer(FT_Face f, uint32_t id, int left, int top, unsigned w, unsigned h) {
    if (!xf_paint_bounds(w,h)) return FT_Err_Invalid_Pixel_Size;
    FT_Error e=FT_Load_Glyph(f,id,FT_LOAD_NO_HINTING|FT_LOAD_NO_BITMAP);
    if (e) return e;
    FT_GlyphSlot slot=f->glyph;
    if (slot->format!=FT_GLYPH_FORMAT_OUTLINE || slot->bitmap.buffer)
        return FT_Err_Invalid_Glyph_Format;
    slot->format=FT_GLYPH_FORMAT_BITMAP;
    FT_Bitmap_Init(&slot->bitmap);
    e=FT_GlyphSlot_Own_Bitmap(slot);
    if (e) return e;
    FT_Memory mem=f->memory;
    uint8_t *pixels=mem->alloc(mem,(long)w*h*4);
    if (!pixels) return FT_Err_Out_Of_Memory;
    slot->bitmap=(FT_Bitmap){.width=w,.rows=h,.pitch=(int)(w*4),.buffer=pixels,
                             .pixel_mode=FT_PIXEL_MODE_BGRA,.num_grays=256};
    slot->bitmap_left=left;
    slot->bitmap_top=top;
    return FT_Err_Ok;
}
#endif

XF_DesignMetrics xf_ft_line_units(FT_Face f) {
    const TT_Header *head=FT_Get_Sfnt_Table(f,FT_SFNT_HEAD);
    const TT_HoriHeader *h=FT_Get_Sfnt_Table(f,FT_SFNT_HHEA);
    if (head && head->Units_Per_EM && h && h->Ascender>h->Descender)
        return (XF_DesignMetrics){head->Units_Per_EM,h->Ascender,h->Descender,
                                  h->Ascender-h->Descender+h->Line_Gap};
    return (XF_DesignMetrics){10,8,-2,10};
}

FT_Error xf_ft_size(FT_Face f, int32_t size26) {
    if (!f || size26<1) return FT_Err_Invalid_Argument;
    if (!xf_fixed_color(f)) return FT_Set_Char_Size(f,0,size26,72,72);
    int best=-1;
    FT_Pos chosen=0;
    for (int i=0;i<f->num_fixed_sizes;i++) {
        FT_Pos s=f->available_sizes[i].y_ppem;
        if (s<=0) continue;
        if (chosen<size26 ? s>chosen : s>=size26 && s<chosen) { chosen=s; best=i; }
    }
    return best<0?FT_Err_Invalid_Pixel_Size:FT_Select_Size(f,best);
}

void xf_hb_fixed_size(hb_font_t *font, int32_t size26) {
    hb_font_set_scale(font,size26,size26);
    unsigned ppem=((unsigned)size26+32)/64;
    hb_font_set_ppem(font,ppem,ppem);
}

/* Box filter on the original premultiplied pixels. Use integer overlap
 * weights so even narrow stems contribute at small display sizes. */
static FT_Error resize_strike(FT_Face face, int size26) {
    FT_GlyphSlot slot=face->glyph;
    FT_Bitmap *b=&slot->bitmap;
    int ppem=face->size->metrics.y_ppem*64;
    if (!ppem || !b->width || !b->rows || size26==ppem) return FT_Err_Ok;
    int channels=b->pixel_mode==FT_PIXEL_MODE_BGRA?4:1;
    if (channels==1 && b->pixel_mode!=FT_PIXEL_MODE_GRAY) return FT_Err_Invalid_Glyph_Format;
    if (b->width>65535 || b->rows>65535 || b->pitch<(int)b->width*channels)
        return FT_Err_Invalid_Pixel_Size;
    unsigned w=(unsigned)FT_MulDiv(b->width,size26,ppem);
    unsigned h=(unsigned)FT_MulDiv(b->rows,size26,ppem);
    if (!w) w=1;
    if (!h) h=1;
    if (w>8192 || h>8192) return FT_Err_Invalid_Pixel_Size;
    FT_Error e=FT_GlyphSlot_Own_Bitmap(slot);
    if (e) return e;
    int pitch=(int)w*channels;
    FT_Memory mem=face->memory;
    uint8_t *dst=mem->alloc(mem,(long)pitch*h);
    if (!dst) return FT_Err_Out_Of_Memory;
    uint64_t area=(uint64_t)b->width*b->rows;
    for (unsigned j=0;j<h;j++) for (unsigned i=0;i<w;i++) {
        unsigned x0=i*b->width, x1=x0+b->width, y0=j*b->rows, y1=y0+b->rows;
        uint64_t sum[4]={0};
        for (unsigned y=y0/h;y*h<y1;y++) {
            unsigned dy=((y+1)*h<y1?(y+1)*h:y1)-(y*h>y0?y*h:y0);
            const uint8_t *src=b->buffer+(size_t)y*b->pitch;
            for (unsigned x=x0/w;x*w<x1;x++) {
                unsigned dx=((x+1)*w<x1?(x+1)*w:x1)-(x*w>x0?x*w:x0);
                for (int c=0;c<channels;c++) sum[c]+=(uint64_t)src[x*channels+c]*dx*dy;
            }
        }
        for (int c=0;c<channels;c++)
            dst[(size_t)j*pitch+i*channels+c]=(uint8_t)((sum[c]+area/2)/area);
    }
    FT_Bitmap scaled=*b;
    scaled.buffer=dst; scaled.width=w; scaled.rows=h; scaled.pitch=pitch;
    FT_Bitmap_Done(slot->library,b);
    *b=scaled;
    slot->bitmap_left=(int)FT_MulDiv(slot->bitmap_left,size26,ppem);
    slot->bitmap_top=(int)FT_MulDiv(slot->bitmap_top,size26,ppem);
    return FT_Err_Ok;
}

FT_Error xf_ft_paint(FT_Face f, uint32_t id, int32_t size26, bool bold,
                     uint16_t palette, uint32_t foreground) {
    return xf_ft_paint_font(f,NULL,id,size26,bold,palette,foreground);
}

FT_Error xf_ft_paint_font(FT_Face f, hb_font_t *font, uint32_t id, int32_t size26, bool bold,
                          uint16_t palette, uint32_t foreground) {
    (void)font;
    if (!f || size26<=0) return FT_Err_Invalid_Argument;
    bool svg=xf_ft_has_svg(f);
    if ((!FT_HAS_COLOR(f) && !svg) || (size26<64 && !xf_fixed_color(f)))
        return palette?FT_Err_Invalid_Argument:xf_ft_render(f,id,size26,bold);
    FT_Palette_Data data={0};
    FT_Error e=FT_Palette_Data_Get(f,&data);
    if (!e && data.num_palettes) {
        if (palette>=data.num_palettes) return FT_Err_Invalid_Argument;
        e=FT_Palette_Select(f,palette,NULL);
        if (!e) e=FT_Palette_Set_Foreground_Color(f,(FT_Color){
            (uint8_t)foreground,(uint8_t)(foreground>>8),(uint8_t)(foreground>>16),255});
        if (e) return e;
    } else if (palette) return FT_Err_Invalid_Argument;
#ifdef XF_COLRV1
    if (data.num_palettes) {
        e=xf_colrv1(f,font,id,size26,palette,foreground);
        if (e!=FT_Err_Unimplemented_Feature) return e;
    }
#endif
    FT_Int32 flags=FT_LOAD_COLOR|FT_LOAD_RENDER|FT_LOAD_NO_HINTING;
    if (svg) {
#ifdef XF_OTSVG
        e=xf_otsvg(f,font,id,size26,foreground);
        if (e!=FT_Err_Unimplemented_Feature) return e;
#endif
        /* No selected SVG layer. Never send the whole document to an
         * unconfigured FreeType SVG hook, or inflate it a second time. */
#ifdef FT_LOAD_NO_SVG
        flags|=FT_LOAD_NO_SVG;
#else
        return xf_ft_render(f,id,size26,bold);
#endif
    }
    e=FT_Load_Glyph(f,id,flags);
    if (e) return e;
    if (xf_fixed_color(f)) return resize_strike(f,size26);
    if (bold && f->glyph->bitmap.pixel_mode!=FT_PIXEL_MODE_BGRA)
        return xf_ft_render(f,id,size26,bold);
    return FT_Err_Ok;
}
