/* XFont | X F O N T | 2026-12-30
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
 * Blend the same text in all three orientations. The font run owns placement. */
#include "xfont_browser.h"
#include "roman.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { W = 864, H = 844 };

static uint32_t pixels[W * H];

static void check(bool ok, const char *why) {
    if (!ok) {
        fprintf(stderr, "vertical: %s\n", why);
        exit(1);
    }
}

static int32_t round_px(int32_t v26) {
    int32_t s = v26 + 32;
    return s >= 0 ? s / 64 : -((-s + 63) / 64);
}

static void draw(XF_GlyphRun *run, XF_FontSet *fonts, const char *text,
                 int32_t x, int32_t y, uint32_t ink, bool vertical, uint8_t orientation) {
    XF_Style style = {
        .direction = vertical ? HB_DIRECTION_TTB : HB_DIRECTION_LTR,
        .language = hb_language_from_string("zh-Hans", -1),
        .orientation = vertical ? orientation : XF_ORIENT_UPRIGHT
    };
    size_t len = strlen(text);
    check(xf_run_shape(run, fonts, text, len, 0, len, &style), "shape");
    XF_Metrics m = xf_run_metrics(run);
    check(m.missing == 0, "missing glyph");
    int32_t pen_x = x * 64;
    int32_t pen_y = y * 64;
    for (size_t i = 0; i < m.count; ++i) {
        const XF_Position *p = xf_run_at(run, i);
        XF_Bitmap b;
        check(p && xf_run_bitmap(run, i, 0, 0, &b) && b.format == XF_A8, "mask");
        int32_t left = round_px(pen_x + p->offset_x) + b.left;
        int32_t top = round_px(pen_y - p->offset_y) - b.top;
        int32_t w = (int32_t)b.width;
        int32_t h = (int32_t)b.height;
        check(left >= 0 && left + w <= W && top >= 0 && top + h <= H, "column bounds");
        uint32_t color = (p->flags & XF_SIDEWAYS) ? 0xff087c69u : ink;
        for (int32_t row = 0; row < h; ++row) {
            const uint8_t *mask = b.pixels + (size_t)row * b.stride;
            roman_ink_row(&pixels[(top + row) * W + left], NULL, (uint8_t *)mask, w, color);
        }
        pen_x += p->advance_x;
        pen_y -= p->advance_y;
    }
}

int main(int argc, char **argv) {
    check(argc == 3, "xfont-vertical latin.ttf cjk.otf");
    XF_FontSet *body = xf_fonts_create();
    XF_FontSet *caption = xf_fonts_create();
    XF_GlyphRun *run = xf_run_create();
    check(body && caption && run, "open");
    check(xf_fonts_add_path(body, argv[1], 40) && xf_fonts_add_path(body, argv[2], 40), "body");
    check(xf_fonts_add_path(caption, argv[1], 20) && xf_fonts_add_path(caption, argv[2], 20), "caption");

    RomanTarget canvas = { pixels, W, H, W };
    check(roman_target_valid(canvas), "canvas");
    roman_clear_rect(canvas, 0, 0, W, H, 0xfff7f5efu);
    roman_clear_rect(canvas, 0, 0, W, 108, 0xff152e32u);
    roman_clear_rect(canvas, 288, 108, 288, 736, 0xffe7f2eau);

    draw(run, body, "XFont", 44, 69, 0xfff7f5efu, false, XF_ORIENT_UPRIGHT);
    draw(run, caption, "VERTICAL TYPE", 195, 66, 0xffa9deccu, false, XF_ORIENT_UPRIGHT);
    draw(run, caption, "\xe7\xbb\xbf\xe8\x89\xb2\xe5\xad\x97\xe5\xbd\xa2\xe5\xb7\xb2\xe9\xa1\xba\xe6\x97\xb6\xe9\x92\x88\xe6\x97\x8b\xe8\xbd\xac 90\xc2\xb0",
         576, 66, 0xffa9deccu, false, XF_ORIENT_UPRIGHT);
    draw(run, caption, "upright", 110, 164, 0xff152e32u, false, XF_ORIENT_UPRIGHT);
    draw(run, caption, "mixed", 403, 164, 0xff152e32u, false, XF_ORIENT_UPRIGHT);
    draw(run, caption, "sideways", 677, 164, 0xff152e32u, false, XF_ORIENT_UPRIGHT);

    const char *sample = "\xe6\x98\xa5\xe6\x97\xa5\xef\xbc\x8c""Coffee 2\xe6\x9d\xaf\xe3\x80\x82";
    draw(run, body, sample, 144, 205, 0xff152e32u, true, XF_ORIENT_UPRIGHT);
    draw(run, body, sample, 432, 205, 0xff152e32u, true, XF_ORIENT_MIXED);
    draw(run, body, sample, 720, 205, 0xff152e32u, true, XF_ORIENT_SIDEWAYS);

    printf("P6\n%d %d\n255\n", W, H);
    for (int32_t i = 0; i < W * H; ++i) {
        uint32_t p = pixels[i];
        putchar((int)((p >> 16) & 255u));
        putchar((int)((p >> 8) & 255u));
        putchar((int)(p & 255u));
    }

    xf_run_destroy(run);
    xf_fonts_destroy(caption);
    xf_fonts_destroy(body);
    return 0;
}
