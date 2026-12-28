// The wire decoder lives exclusively in CX. Keep compiler-specific types local.
#include "xfont.h"
#include "xfont.inc"

bool xf_open(XF_Font *font, const void *bytes, size_t length) {
    if (!font) return false;
    *font = (XF_Font){0};
    Cx_XFont f = {0};
    if (!Cx_XFont__open(&f, (CxSlice_u8){bytes, length})) return false;
    *font = (XF_Font){bytes, length, (int32_t)Cx_XFont__size(&f), Cx_XFont__ascent(&f),
                      Cx_XFont__descent(&f), Cx_XFont__line_height(&f)};
    return true;
}

bool xf_lookup(const XF_Font *font, const char *text, size_t bytes, XF_Run *run) {
    if (!run) return false;
    *run = (XF_Run){0};
    if (!font || !font->data || !text) return false;
    Cx_XFont f = {{font->data, font->length}};
    Cx_XRun r = {0};
    if (!Cx_XFont__lookup(&f, (CxStr){(const uint8_t *)text, bytes}, &r)) return false;
    *run = (XF_Run){r.bytes.ptr, r.bytes.len, r.glyphs, r.first, r.count, r.advance, r.rtl};
    return true;
}

bool xf_glyph(const XF_Run *run, size_t index, XF_Glyph *glyph) {
    if (!run || !run->data || !glyph) return false;
    Cx_XRun r = {{run->data,run->length},run->glyphs,run->first,run->count,run->advance,run->rtl};
    Cx_XGlyph g;
    if (!Cx_XRun__glyph(&r, index, &g)) return false;
    *glyph = (XF_Glyph){g.id, g.cluster, g.advance, g.offset_x, g.offset_y,
                        g.left, g.top, g.width, g.height, g.mask.ptr};
    return true;
}
