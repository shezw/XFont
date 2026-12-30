/* XFont | X F O N T | 2026-12-30
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
 * Host example. On a device, pass the flash slice directly to xf_open(). */
#include "xfont.h"
#include <stdio.h>
#include <string.h>

static uint8_t storage[65536];

static int32_t round_px(int32_t v26) {
    int32_t s = v26 + 32;
    return s >= 0 ? s / 64 : -((-s + 63) / 64);
}

int main(int argc, char **argv) {
    if (argc < 3) {
        printf("usage: label FONT.xfp TEXT\n");
        return 0;
    }
    FILE *fp = fopen(argv[1], "rb");
    if (!fp) return 1;
    size_t n = fread(storage, 1, sizeof storage, fp);
    fclose(fp);
    XF_Font font;
    XF_Run run;
    if (n >= sizeof storage || !xf_open(&font, storage, n)) return 2;
    if (!xf_lookup(&font, argv[2], strlen(argv[2]), &run)) return 3;
    printf("%d px, %zu glyphs, advance %.3f px\n",
           font.size, run.count, (double)run.advance / 64.0);
    XF_Glyph glyph;
    int32_t pen = 0;
    for (size_t i = 0; i < run.count; ++i) {
        if (!xf_glyph(&run, i, &glyph)) return 4;
        int32_t x = round_px(pen + glyph.offset_x) + glyph.left;
        int32_t y = -round_px(glyph.offset_y) - glyph.top;
        printf("gid=%u byte=%u x=%d y=%d mask=%zux%zu\n",
               glyph.id, glyph.cluster, x, y, glyph.width, glyph.height);
        pen += glyph.advance;
    }
    return pen == run.advance ? 0 : 5;
}
