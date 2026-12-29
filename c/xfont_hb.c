#include "xfont_hb.h"
#include <limits.h>
#include FT_OUTLINE_H

#define XF_LOAD (FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP)

void xf_hb_close(XF_HB *ctx) {
    if (!ctx) return;
    hb_buffer_destroy(ctx->buffer);
    hb_font_destroy(ctx->font);
    *ctx = (XF_HB){0};
}

bool xf_hb_init(XF_HB *ctx, FT_Face face) {
    if (!ctx) return false;
    *ctx = (XF_HB){0};
    if (!face || !face->size || !face->size->metrics.y_ppem) return false;
    ctx->face = face;
    ctx->font = hb_ft_font_create_referenced(face);
    ctx->buffer = hb_buffer_create();
    if (ctx->font == hb_font_get_empty() || ctx->buffer == hb_buffer_get_empty()) {
        xf_hb_close(ctx);
        return false;
    }
    hb_ft_font_set_load_flags(ctx->font, XF_LOAD);
    return true;
}

bool xf_hb_shape(XF_HB *ctx, const char *utf8, size_t bytes,
                 const hb_segment_properties_t *props,
                 const hb_feature_t *features, unsigned feature_count) {
    if (!ctx || !ctx->buffer || !utf8 || !bytes || bytes > INT_MAX ||
        (!features && feature_count)) return false;
    hb_buffer_t *b = ctx->buffer;
    hb_buffer_reset(b);
    hb_buffer_set_flags(b, HB_BUFFER_FLAG_BOT | HB_BUFFER_FLAG_EOT);
    hb_buffer_set_cluster_level(b, HB_BUFFER_CLUSTER_LEVEL_MONOTONE_GRAPHEMES);
    if (props) hb_buffer_set_segment_properties(b, props);
    if (!hb_buffer_get_language(b)) hb_buffer_set_language(b, hb_language_from_string("und", -1));
    hb_buffer_add_utf8(b, utf8, (int)bytes, 0, (int)bytes);
    hb_buffer_guess_segment_properties(b);
    return HB_DIRECTION_IS_HORIZONTAL(hb_buffer_get_direction(b)) &&
           hb_shape_full(ctx->font, b, features, feature_count, NULL) &&
           hb_buffer_allocation_successful(b);
}

bool xf_hb_run32(hb_font_t *font, hb_buffer_t *buffer, const uint32_t *line,
                 size_t total, size_t start, size_t length, hb_direction_t direction,
                 hb_script_t script, hb_language_t language) {
    return HB_DIRECTION_IS_HORIZONTAL(direction) &&
        xf_hb_run32_ex(font,buffer,line,total,start,length,direction,script,language,
                       NULL,0,HB_BUFFER_FLAG_DEFAULT);
}

bool xf_hb_run32_ex(hb_font_t *font, hb_buffer_t *buffer, const uint32_t *line,
                    size_t total, size_t start, size_t length, hb_direction_t direction,
                    hb_script_t script, hb_language_t language,
                    const hb_feature_t *features, unsigned count, hb_buffer_flags_t extra) {
    if (!font || !buffer || !line || total > INT_MAX || !length || start > total ||
        length > total-start || !HB_DIRECTION_IS_VALID(direction) || (count && !features))
        return false;
    hb_buffer_clear_contents(buffer);
    hb_buffer_set_direction(buffer, direction);
    hb_buffer_set_script(buffer, script);
    hb_buffer_set_language(buffer, language);
    hb_buffer_set_cluster_level(buffer, HB_BUFFER_CLUSTER_LEVEL_MONOTONE_GRAPHEMES);
    unsigned flags = (unsigned)extra & ~(HB_BUFFER_FLAG_BOT | HB_BUFFER_FLAG_EOT);
    if (start == 0) flags |= HB_BUFFER_FLAG_BOT;
    if (length == total-start) flags |= HB_BUFFER_FLAG_EOT;
    hb_buffer_set_flags(buffer, (hb_buffer_flags_t)flags);
    hb_buffer_add_utf32(buffer, line, (int)total, (unsigned)start, (int)length);
    if (!count) hb_shape(font,buffer,NULL,0);
    else if (!hb_shape_full(font,buffer,features,count,NULL)) return false;
    return hb_buffer_allocation_successful(buffer) &&
           hb_buffer_get_content_type(buffer)==HB_BUFFER_CONTENT_TYPE_GLYPHS;
}

static bool selector(uint32_t cp) {
    return (cp>=0xfe00 && cp<=0xfe0f) || (cp>=0xe0100 && cp<=0xe01ef) ||
           (cp>=0x180b && cp<=0x180d) || cp==0x180f;
}

XF_Match xf_hb_match32(hb_font_t *font, hb_buffer_t *b, const uint32_t *cp, size_t n,
                       const hb_segment_properties_t *props, const hb_feature_t *features,
                       unsigned count) {
    if (!font || !b || !cp || !n || n>INT_MAX || (count && !features))
        return XF_MATCH_ERROR;
    bool variant=true, joined=false, symbol=false, sequence=false;
    for (size_t i=0; i<n; ++i) {
        uint32_t c=cp[i];
        if (i && selector(c)) {
            hb_codepoint_t g;
            if (!hb_font_get_variation_glyph(font,cp[i-1],c,&g) || !g) variant=false;
        }
        if (c==0x200d) joined=true;
        if (hb_unicode_general_category(hb_unicode_funcs_get_default(),c)==
            HB_UNICODE_GENERAL_CATEGORY_OTHER_SYMBOL) symbol=true;
        if (i && ((c>=0x1f3fb && c<=0x1f3ff) || (c>=0x1f1e6 && c<=0x1f1ff) ||
                  (c>=0xe0020 && c<=0xe007f) || c==0x20e3)) sequence=true;
    }
    hb_buffer_reset(b);
    hb_buffer_set_flags(b,HB_BUFFER_FLAG_BOT | HB_BUFFER_FLAG_EOT |
                          HB_BUFFER_FLAG_REMOVE_DEFAULT_IGNORABLES);
    if (props) hb_buffer_set_segment_properties(b,props);
    if (!hb_buffer_get_language(b)) hb_buffer_set_language(b,hb_language_from_string("und",-1));
    hb_buffer_add_utf32(b,cp,(int)n,0,(int)n);
    hb_buffer_guess_segment_properties(b);
    if (!hb_shape_full(font,b,features,count,NULL) || !hb_buffer_allocation_successful(b))
        return XF_MATCH_ERROR;
    unsigned size;
    const hb_glyph_info_t *info=hb_buffer_get_glyph_infos(b,&size);
    for (unsigned i=0; i<size; ++i)
        if (!info[i].codepoint) return XF_MATCH_MISSING;
    if (!variant || ((sequence || (joined && symbol)) && size!=1)) return XF_MATCH_BASE;
    return XF_MATCH_FULL;
}

FT_Error xf_ft_render(FT_Face face, uint32_t id, int32_t size26, bool bold) {
    if (!face || size26 <= 0) return FT_Err_Invalid_Argument;
    const bool edit = bold || size26 < 64;
    FT_Error error = FT_Load_Glyph(face,id,XF_LOAD | (edit ? 0 : FT_LOAD_RENDER));
    if (error || !edit) return error;
    FT_GlyphSlot slot = face->glyph;
    if (slot->format == FT_GLYPH_FORMAT_OUTLINE) {
        if (size26 < 64) {
            FT_Fixed scale = size26 * 1024;
            FT_Matrix transform = {scale,0,0,scale};
            FT_Outline_Transform(&slot->outline,&transform);
        }
        if (bold) {
            FT_Pos strength = size26 < 512 ? 16 : size26 / 32;
            error = FT_Outline_EmboldenXY(&slot->outline,strength,0);
            if (error) return error;
            FT_Outline_Translate(&slot->outline,-(strength/2),0);
        }
    }
    return FT_Render_Glyph(slot,FT_RENDER_MODE_NORMAL);
}

bool xf_hb_raster(XF_HB *ctx, uint32_t id, XF_Glyph *out) {
    if (!ctx || !ctx->face || !out || xf_ft_render(ctx->face,id,ctx->face->size->metrics.y_ppem*64,false)) return false;
    FT_GlyphSlot g = ctx->face->glyph;
    FT_Bitmap b = g->bitmap;
    if (b.width && b.rows && (b.pixel_mode != FT_PIXEL_MODE_GRAY ||
        b.pitch < 0 || (unsigned)b.pitch != b.width || b.num_grays != 256)) return false;
    *out = (XF_Glyph){.id=id, .left=g->bitmap_left, .top=g->bitmap_top,
                      .width=b.width, .height=b.rows, .mask=b.buffer};
    return true;
}
