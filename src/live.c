/* XFont | X F O N T | 2026-12-30
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
 * Owning file-based single-face live shaper backed by HarfBuzz and FreeType. */
#include "xfont_hb.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

struct XF_Live {
    FT_Library lib;
    FT_Face face;
    XF_HB hb;
};

void xf_live_close(XF_Live *live) {
    if (!live) return;
    xf_hb_close(&live->hb);
    if (live->face) FT_Done_Face(live->face);
    if (live->lib) FT_Done_FreeType(live->lib);
    free(live);
}

XF_Live *xf_live_open(const char *path, uint32_t px) {
    if (!path || !px || px > 256u) return NULL;
    XF_Live *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    if (FT_Init_FreeType(&s->lib) || FT_New_Face(s->lib, path, 0, &s->face) ||
        FT_Select_Charmap(s->face, FT_ENCODING_UNICODE) ||
        FT_Set_Pixel_Sizes(s->face, 0, px) || !xf_hb_init(&s->hb, s->face)) {
        xf_live_close(s);
        return NULL;
    }
    return s;
}

bool xf_live_shape(XF_Live *live, const char *utf8, size_t bytes,
                   const char *language, XF_LiveMetrics *out) {
    if (out) *out = (XF_LiveMetrics){0};
    if (!live || !utf8 || !bytes) return false;
    hb_segment_properties_t props = HB_SEGMENT_PROPERTIES_DEFAULT;
    if (language && language[0]) {
        size_t lang_len = strlen(language);
        if (lang_len > INT_MAX) return false;
        props.language = hb_language_from_string(language, (int)lang_len);
    } else {
        props.language = hb_language_from_string("und", 3);
    }
    if (!xf_hb_shape(&live->hb, utf8, bytes, &props, NULL, 0)) return false;
    unsigned n = 0;
    const hb_glyph_info_t *info = hb_buffer_get_glyph_infos(live->hb.buffer, &n);
    const hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(live->hb.buffer, NULL);
    int64_t width = 0;
    for (unsigned i = 0; i < n; ++i) {
        if (!info[i].codepoint || pos[i].y_advance) return false;
        width += pos[i].x_advance;
    }
    if (!n || width < INT32_MIN || width > INT32_MAX) return false;
    if (out) {
        out->count = n;
        out->advance = (int32_t)width;
        out->rtl = hb_buffer_get_direction(live->hb.buffer) == HB_DIRECTION_RTL;
    }
    return true;
}

bool xf_live_glyph(XF_Live *live, size_t index, XF_Glyph *out) {
    if (!live || !out || index >= hb_buffer_get_length(live->hb.buffer)) return false;
    hb_glyph_info_t info = hb_buffer_get_glyph_infos(live->hb.buffer, NULL)[index];
    hb_glyph_position_t pos = hb_buffer_get_glyph_positions(live->hb.buffer, NULL)[index];
    XF_Glyph g;
    if (!xf_hb_raster(&live->hb, info.codepoint, &g)) return false;
    g.cluster = info.cluster;
    g.advance = pos.x_advance;
    g.offset_x = pos.x_offset;
    g.offset_y = pos.y_offset;
    *out = g;
    return true;
}
