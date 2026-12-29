// Optional CX file-based owner. Scalars cross the ABI, generated CX struct layouts do not.
#include "live.h"
#include <limits.h>
#include <stdlib.h>

typedef struct {
    FT_Library lib;
    FT_Face face;
    XF_HB hb;
} Live;

XF_HB *xf_live_hb(void *handle) {
    return handle ? &((Live *)handle)->hb : NULL;
}

void xf_live_close(void *handle) {
    Live *s = handle;
    if (!s) return;
    xf_hb_close(&s->hb);
    if (s->face) FT_Done_Face(s->face);
    if (s->lib) FT_Done_FreeType(s->lib);
    free(s);
}

void *xf_live_open(const char *path, uint32_t px) {
    if (!path || !px || px > 256) return NULL;
    Live *s = calloc(1,sizeof *s);
    if (!s) return NULL;
    if (FT_Init_FreeType(&s->lib) || FT_New_Face(s->lib,path,0,&s->face) ||
        FT_Select_Charmap(s->face,FT_ENCODING_UNICODE) ||
        FT_Set_Pixel_Sizes(s->face,0,px) || !xf_hb_init(&s->hb,s->face)) {
        xf_live_close(s);
        return NULL;
    }
    return s;
}

bool xf_live_shape(void *handle, const uint8_t *text, size_t len, const uint8_t *lang,
                   size_t lang_len, size_t *count, int32_t *advance, bool *rtl) {
    Live *s = handle;
    if (!s || !lang || !lang_len || lang_len > INT_MAX) return false;
    hb_segment_properties_t props = HB_SEGMENT_PROPERTIES_DEFAULT;
    props.language = hb_language_from_string((const char *)lang,(int)lang_len);
    if (!xf_hb_shape(&s->hb,(const char *)text,len,&props,NULL,0)) return false;
    unsigned n;
    const hb_glyph_info_t *info = hb_buffer_get_glyph_infos(s->hb.buffer,&n);
    const hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(s->hb.buffer,NULL);
    int64_t width = 0;
    for (unsigned i=0; i<n; ++i) {
        if (!info[i].codepoint || pos[i].y_advance) return false;
        width += pos[i].x_advance;
    }
    if (!n || width < INT32_MIN || width > INT32_MAX) return false;
    *count = n;
    *advance = (int32_t)width;
    *rtl = hb_buffer_get_direction(s->hb.buffer)==HB_DIRECTION_RTL;
    return true;
}

const uint8_t *xf_live_read(void *handle, size_t index, uint32_t *id, uint32_t *cluster,
                            int32_t *advance, int32_t *dx, int32_t *dy, int32_t *left,
                            int32_t *top, size_t *w, size_t *h) {
    Live *s = handle;
    if (!s || index >= hb_buffer_get_length(s->hb.buffer)) return NULL;
    hb_glyph_info_t info = hb_buffer_get_glyph_infos(s->hb.buffer,NULL)[index];
    hb_glyph_position_t pos = hb_buffer_get_glyph_positions(s->hb.buffer,NULL)[index];
    XF_Glyph g;
    if (!xf_hb_raster(&s->hb,info.codepoint,&g)) return NULL;
    *id=info.codepoint; *cluster=info.cluster; *advance=pos.x_advance;
    *dx=pos.x_offset; *dy=pos.y_offset; *left=g.left; *top=g.top;
    *w=g.width; *h=g.height;
    static const uint8_t empty = 0;
    return g.width && g.height ? g.mask : &empty;
}
