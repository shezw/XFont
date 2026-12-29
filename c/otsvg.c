/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "paint.h"
#include "svg_render.h"
#include <hb-ot.h>

#ifndef FT_HAS_SVG
#error XFONT_OTSVG needs FreeType 2.12 or newer with SVG table support
#endif

typedef struct {
    FT_Face face;
    uint32_t glyph;
    FT_Error error;
} Target;

/* Keep at most one parsed SVG document per shaping instance. The raw
 * sub-blob pins the document identity, including non-contiguous ID ranges
 * in the same table. Closing or replacing the font drops both references. */
typedef struct {
    FT_Memory memory;
    hb_blob_t *bytes;
    XF_SvgDoc *doc;
} Cache;
static hb_user_data_key_t key;

static void discard(void *user) {
    Cache *c=user;
    xf_svg_close(c->doc);
    hb_blob_destroy(c->bytes);
    c->memory->free(c->memory,c);
}

static int lookup(FT_Face ft, hb_font_t *font, hb_blob_t *bytes, XF_SvgDoc **out) {
    unsigned size=0;
    const char *data=hb_blob_get_data(bytes,&size);
    if (!size) return XF_SVG_SKIP;
    Cache *c=hb_font_get_user_data(font,&key);
    if (!c) {
        c=ft->memory->alloc(ft->memory,sizeof *c);
        if (!c) return XF_SVG_NOMEM;
        *c=(Cache){.memory=ft->memory};
        if (!hb_font_set_user_data(font,&key,c,discard,false)) {
            discard(c);
            return XF_SVG_NOMEM;
        }
    }
    if (!c->bytes || size!=hb_blob_get_length(c->bytes) || data!=hb_blob_get_data(c->bytes,NULL)) {
        xf_svg_close(c->doc);
        hb_blob_destroy(c->bytes);
        c->bytes=NULL;
        int result=xf_svg_open((const uint8_t *)data,size,ft->units_per_EM,&c->doc);
        if (result==XF_SVG_NOMEM) return result;
        c->bytes=hb_blob_reference(bytes);
    }
    *out=c->doc;
    return c->doc?XF_SVG_OK:XF_SVG_SKIP;
}

static uint8_t *surface(void *user, int left, int top, unsigned width, unsigned height) {
    Target *t=user;
    t->error=xf_paint_buffer(t->face,t->glyph,left,top,width,height);
    return t->error?NULL:t->face->glyph->bitmap.buffer;
}

FT_Error xf_otsvg(FT_Face ft, hb_font_t *source, uint32_t id, int32_t size26,
                  uint32_t foreground) {
    hb_font_t *temp=source?NULL:hb_ft_font_create_referenced(ft);
    if (!source) source=temp;
    if (source==hb_font_get_empty()) return FT_Err_Out_Of_Memory;
    hb_blob_t *bytes=hb_ot_color_glyph_reference_svg(hb_font_get_face(source),id);
    XF_SvgDoc *doc=NULL;
    Target target={ft,id,FT_Err_Ok};
    int result=lookup(ft,source,bytes,&doc);
    if (result==XF_SVG_OK) result=xf_svg_render(doc,id,size26,foreground,surface,&target);
    hb_blob_destroy(bytes);
    hb_font_destroy(temp);
    if (target.error) return target.error;
    if (result==XF_SVG_LIMIT) return FT_Err_Invalid_Pixel_Size;
    if (result==XF_SVG_NOMEM) return FT_Err_Out_Of_Memory;
    return result==XF_SVG_OK?FT_Err_Ok:FT_Err_Unimplemented_Feature;
}
