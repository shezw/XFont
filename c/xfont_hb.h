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
/* Layout engines may retain their own font, buffer, allocator and cache.
 * Clusters from this interface index UTF-32 code points relative to line[0].
 * 'start' and 'length' select a single direction/script within the full line. */
bool xf_hb_run32(hb_font_t *font, hb_buffer_t *buffer, const uint32_t *line,
                 size_t total, size_t start, size_t length, hb_direction_t direction,
                 hb_script_t script, hb_language_t language);
/* Feature ranges use the same line-relative indices as output clusters. Pass
 * HB_BUFFER_FLAG_PRODUCE_UNSAFE_TO_CONCAT for editable runs. BOT and EOT are
 * derived from the selected range. The compatibility wrapper is horizontal. */
bool xf_hb_run32_ex(hb_font_t *font, hb_buffer_t *buffer, const uint32_t *line,
                    size_t total, size_t start, size_t length, hb_direction_t direction,
                    hb_script_t script, hb_language_t language,
                    const hb_feature_t *features, unsigned count, hb_buffer_flags_t extra);
/* Probe exactly one extended grapheme. A base-only match is usable if no
 * later font supports the requested variant or joined emoji presentation.
 * The probe consumes buffer contents. Pass NULL props for Unicode defaults. */
typedef enum {
    XF_MATCH_ERROR = -1, XF_MATCH_MISSING, XF_MATCH_BASE, XF_MATCH_FULL
} XF_Match;
XF_Match xf_hb_match32(hb_font_t *, hb_buffer_t *, const uint32_t *, size_t,
                       const hb_segment_properties_t *, const hb_feature_t *, unsigned);
/* Face already sized to max(64, size26) by the owner. On success the FT slot
 * holds the rendered glyph. Keep the original FT error for host accounting. */
FT_Error xf_ft_render(FT_Face face, uint32_t id, int32_t size26, bool bold);

/* Source slot and mask are borrowed until next use of the face. */
bool xf_hb_raster(XF_HB *ctx, uint32_t id, XF_Glyph *bitmap);

/* Owning file-based single-face live shaper. Reuses one HarfBuzz buffer.
 * Masks returned by xf_live_glyph borrow the slot until the next call on live. */
typedef struct XF_Live XF_Live;
typedef struct {
    size_t count;
    int32_t advance;
    bool rtl;
} XF_LiveMetrics;

XF_Live *xf_live_open(const char *path, uint32_t px);
void xf_live_close(XF_Live *live);
bool xf_live_shape(XF_Live *live, const char *utf8, size_t bytes,
                   const char *language, XF_LiveMetrics *out);
bool xf_live_glyph(XF_Live *live, size_t index, XF_Glyph *out);
#ifdef __cplusplus
}
#endif
#endif
