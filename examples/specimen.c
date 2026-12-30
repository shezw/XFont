/* XFont | X F O N T | 2026-12-30
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
 * XFont supplies runs, Roman blends borrowed A8 rows onto a premultiplied surface. */
#include "xfont.h"
#include "roman.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { W = 960, H = 600 };

static uint32_t image[W * H];
static uint8_t pack[131072];
static uint8_t captions[16384];

static void check(bool ok, const char *why) {
    if (!ok) {
        fprintf(stderr, "specimen: %s\n", why);
        exit(1);
    }
}

static int32_t round_px(int32_t v26) {
    int32_t s = v26 + 32;
    return s >= 0 ? s / 64 : -((-s + 63) / 64);
}

static void load(XF_Font *font, const char *path, uint8_t *bytes, size_t cap) {
    FILE *f = fopen(path, "rb");
    check(f != NULL, "open file");
    size_t n = fread(bytes, 1, cap, f);
    fclose(f);
    check(n < cap && xf_open(font, bytes, n), "font size or format");
}

static void ink(const XF_Glyph *glyph, int32_t pen, int32_t baseline, uint32_t color) {
    int32_t x = round_px(pen + glyph->offset_x) + glyph->left;
    int32_t y = baseline - round_px(glyph->offset_y) - glyph->top;
    int32_t w = (int32_t)glyph->width;
    int32_t start = x < 0 ? -x : 0;
    int32_t end = x + w > W ? W - x : w;
    if (start >= end) return;
    for (int32_t j = 0; j < (int32_t)glyph->height; ++j) {
        if (y + j < 0 || y + j >= H) continue;
        size_t offset = (size_t)(j * w + start);
        roman_ink_row(&image[(y + j) * W + x + start], NULL,
                      (uint8_t *)(glyph->mask + offset), end - start, color);
    }
}

static void label(const XF_Font *font, const char *text, int32_t x, int32_t y, uint32_t color) {
    XF_Run run;
    check(xf_lookup(font, text, strlen(text), &run), "missing label");
    XF_Glyph g;
    int32_t pen = x * 64;
    for (size_t i = 0; i < run.count; ++i) {
        check(xf_glyph(&run, i, &g), "glyph");
        ink(&g, pen, y, color);
        pen += g.advance;
    }
}

static void fill_rect(RomanTarget dst, RomanWindow full,
                      float x, float y, float w, float h, uint32_t argb, float r) {
    RomanShape box = {
        .bounds = { x, y, x + w, y + h },
        .rx = { r, r, r, r },
        .ry = { r, r, r, r }
    };
    roman_fill_box(dst, full, &box, NULL, argb);
}

int main(int argc, char **argv) {
    check(argc == 6, "specimen captions.xfp latin.xfp arabic.xfp devanagari.xfp chinese.xfp");
    RomanTarget canvas = { image, W, H, W };
    RomanWindow full = { 0.0f, 0.0f, (float)W, (float)H };
    check(roman_target_valid(canvas), "frame");
    roman_clear_rect(canvas, 0, 0, W, H, 0xfff7f5efu);
    fill_rect(canvas, full, 0, 0, W, 120, 0xff152e32u, 0);

    XF_Font small, font;
    load(&small, argv[1], captions, sizeof captions);
    load(&font, argv[2], pack, sizeof pack);
    label(&font, "XFont", 48, 79, 0xfff7f5efu);
    label(&small, "C11   /   ROMAN", 240, 73, 0xff92e3c0u);

    XF_Glyph clock[5];
    check(xf_cells(&small, "12:48", 5, clock, 5), "digits");
    int32_t pen = 858 * 64;
    for (size_t i = 0; i < 5; ++i) {
        ink(&clock[i], pen, 72, 0xfff7f5efu);
        pen += clock[i].advance;
    }

    for (int32_t i = 0; i < 4; ++i) {
        float top = (float)(i * 120 + 120);
        fill_rect(canvas, full, 49, top + 55, 9, 9, 0xff158364u, 5);
        fill_rect(canvas, full, 248, top + 78, 660, 1, 0xffdfdfd6u, 0);
        fill_rect(canvas, full, 48, top + 119, 860, 1, 0xffd3d4cbu, 0);
    }

    label(&small, "LATIN", 78, 187, 0xff246451u);
    label(&small, "ARABIC", 78, 307, 0xff246451u);
    label(&small, "DEVANAGARI", 78, 427, 0xff246451u);
    label(&small, "CHINESE", 78, 547, 0xff246451u);

    label(&font, "office   AVATAR", 248, 198, 0xff152e32u);
    load(&font, argv[3], pack, sizeof pack);
    label(&font, "\xd8\xa7\xd9\x84\xd8\xb3\xd9\x8e\xd9\x91\xd9\x84\xd9\x8e\xd8\xa7\xd9\x85\xd9\x8f"
                 " \xd8\xb9\xd9\x8e\xd9\x84\xd9\x8e\xd9\x8a\xd9\x92\xd9\x83\xd9\x8f\xd9\x85\xd9\x92",
          248, 318, 0xff152e32u);
    load(&font, argv[4], pack, sizeof pack);
    label(&font, "नमस्ते", 248, 438, 0xff152e32u);
    load(&font, argv[5], pack, sizeof pack);
    label(&font, "正在播放", 248, 558, 0xff152e32u);

    printf("P6\n%d %d\n255\n", W, H);
    for (int32_t i = 0; i < W * H; ++i) {
        uint32_t p = image[i];
        putchar((int)((p >> 16) & 255u));
        putchar((int)((p >> 8) & 255u));
        putchar((int)(p & 255u));
    }
    return 0;
}
