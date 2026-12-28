#include "xfont_hb.h"
#include <limits.h>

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

bool xf_hb_raster(XF_HB *ctx, uint32_t id, XF_Glyph *out) {
    if (!ctx || !ctx->face || !out || FT_Load_Glyph(ctx->face, id, XF_LOAD)) return false;
    FT_GlyphSlot g = ctx->face->glyph;
    if (FT_Render_Glyph(g, FT_RENDER_MODE_NORMAL)) return false;
    FT_Bitmap b = g->bitmap;
    if (b.width && b.rows && (b.pixel_mode != FT_PIXEL_MODE_GRAY ||
        b.pitch < 0 || (unsigned)b.pitch != b.width || b.num_grays != 256)) return false;
    *out = (XF_Glyph){.id=id, .left=g->bitmap_left, .top=g->bitmap_top,
                      .width=b.width, .height=b.rows, .mask=b.buffer};
    return true;
}
