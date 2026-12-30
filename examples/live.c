/* XFont | X F O N T | 2026-12-30
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
 * Single-face live shaping example backed by HarfBuzz and FreeType. */
#include "xfont_hb.h"
#include <stdio.h>
#include <string.h>

static int32_t round_px(int32_t v26) {
    int32_t s = v26 + 32;
    return s >= 0 ? s / 64 : -((-s + 63) / 64);
}

int main(int argc, char **argv) {
    if (argc != 3) return 1;
    XF_Live *font = xf_live_open(argv[1], 24);
    if (!font) return 2;
    XF_LiveMetrics metrics;
    if (!xf_live_shape(font, argv[2], strlen(argv[2]), "und", &metrics)) {
        xf_live_close(font);
        return 3;
    }
    printf("24 px, %zu glyphs, advance %.3f px\n",
           metrics.count, (double)metrics.advance / 64.0);
    XF_Glyph glyph;
    int32_t pen = 0;
    for (size_t i = 0; i < metrics.count; ++i) {
        if (!xf_live_glyph(font, i, &glyph)) {
            xf_live_close(font);
            return 4;
        }
        int32_t x = round_px(pen + glyph.offset_x) + glyph.left;
        int32_t y = -round_px(glyph.offset_y) - glyph.top;
        printf("gid=%u byte=%u x=%d y=%d mask=%zux%zu\n",
               glyph.id, glyph.cluster, x, y, glyph.width, glyph.height);
        pen += glyph.advance;
    }
    xf_live_close(font);
    return pen == metrics.advance ? 0 : 5;
}
