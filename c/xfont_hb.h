#ifndef XFONT_HB_H
#define XFONT_HB_H
#include "xfont.h"
#include <hb-ft.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Optional live backend, separate from the XFP1 reader. One sized FT_Face per
 * context. Owner keeps the face alive and size unchanged until xf_hb_close. */
typedef struct {
    FT_Face face;
    hb_font_t *font;
    hb_buffer_t *buffer;
} XF_HB;

bool xf_hb_init(XF_HB *ctx, FT_Face face);
void xf_hb_close(XF_HB *ctx);
/* Supply one horizontal script/direction run, already split by the layout engine.
 * NULL properties infer script/direction with language "und". On success inspect
 * ctx->buffer until the next call. Glyph id 0 means the caller needs a fallback. */
bool xf_hb_shape(XF_HB *ctx, const char *utf8, size_t bytes,
                 const hb_segment_properties_t *props,
                 const hb_feature_t *features, unsigned feature_count);
/* Source slot and mask are borrowed until next use of the face. */
bool xf_hb_raster(XF_HB *ctx, uint32_t id, XF_Glyph *bitmap);
#ifdef __cplusplus
}
#endif
#endif
