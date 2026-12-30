/* XFont | X F O N T | 2026-12-30
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
 * Dynamic browser shaping example: fallback, carets, editing, vertical, variable, color, local. */
#include "xfont_browser.h"
#include <stdio.h>
#include <string.h>

static bool shape_text(XF_GlyphRun *run, XF_FontSet *fonts, const char *text, const XF_Style *style) {
    size_t len = strlen(text);
    return xf_run_shape(run, fonts, text, len, 0, len, style);
}

int main(int argc, char **argv) {
    if (argc < 3 || argc > 6) return 1;
    XF_FontSet *fonts = xf_fonts_create();
    if (!fonts) return 2;
    if (!xf_fonts_add_path(fonts, argv[1], 32) || !xf_fonts_add_path(fonts, argv[2], 32)) {
        xf_fonts_destroy(fonts);
        return 3;
    }

    XF_GlyphRun *run = xf_run_create();
    if (!run) {
        xf_fonts_destroy(fonts);
        return 4;
    }

    int rc = 0;
    XF_Style s = {
        .direction = HB_DIRECTION_LTR,
        .language = hb_language_from_string("zh-Hans", -1),
        .editable = true
    };
    if (!shape_text(run, fonts, "office\xe4\xb8\xad\xe6\x96\x87", &s)) { rc = 5; goto done; }
    XF_Metrics m = xf_run_metrics(run);
    if (m.missing != 0 || m.count != 6) { rc = 6; goto done; }

    int64_t width = 0;
    const XF_Position *glyph = NULL;
    for (size_t i = 0; i < m.count; ++i) {
        glyph = xf_run_at(run, i);
        if (!glyph) { rc = 7; goto done; }
        width += glyph->advance_x;
        printf("face=%u id=%u bytes=[%u,%u)\n", glyph->face, glyph->id, glyph->start, glyph->end);
    }
    if (width != m.advance_x || !glyph || glyph->face != 1 || glyph->end != 12) { rc = 8; goto done; }

    int64_t coord = 0;
    uint32_t byte = 0;
    if (!xf_run_caret(run, 2, &coord) || !xf_run_hit(run, coord, &byte) || byte != 2) { rc = 9; goto done; }

    XF_Glyph mask;
    if (!xf_run_raster(run, 5, &mask) || mask.width == 0) { rc = 10; goto done; }
    XF_Bitmap image;
    if (!xf_run_bitmap(run, 5, 0, 0, &image) || image.format != XF_A8 || image.width != mask.width) { rc = 20; goto done; }

    XF_EditStats stats;
    if (xf_run_edit(run, 7, 1, "x", 1, &stats) || xf_run_metrics(run).count != 6) { rc = 27; goto done; }
    if (!xf_run_edit(run, 6, 6, "!", 1, &stats) || !(glyph = xf_run_at(run, 4)) || glyph->end != 7) { rc = 28; goto done; }

    const char *cjk20 = "\xe4\xb8\x80\xe4\xba\x8c\xe4\xb8\x89\xe5\x9b\x9b\xe4\xba\x94"
                        "\xe5\x85\xad\xe4\xb8\x83\xe5\x85\xab\xe4\xb9\x9d\xe5\x8d\x81"
                        "\xe7\x94\xb2\xe4\xb9\x99\xe4\xb8\x99\xe4\xb8\x81\xe6\x88\x8a"
                        "\xe5\xb7\xb1\xe5\xba\x9a\xe8\xbe\x9b\xe5\xa3\xac\xe7\x99\xb8";
    XF_Style edit_ltr = { .direction = HB_DIRECTION_LTR, .editable = true };
    if (!shape_text(run, fonts, cjk20, &edit_ltr)) { rc = 29; goto done; }
    if (!xf_run_edit(run, 24, 3, "\xe4\xb9\x9d\xe6\x9c\x88", 6, &stats) ||
        stats.reused_glyphs == 0 || stats.shaped_bytes >= 63) { rc = 30; goto done; }
    xf_run_trim(run);
    if (xf_run_edit(run, 0, 0, "A", 1, &stats) || xf_run_metrics(run).count != 0) { rc = 31; goto done; }

    hb_feature_t feats[2];
    if (!hb_feature_from_string("kern=0", -1, &feats[0]) ||
        !hb_feature_from_string("liga=0", -1, &feats[1])) { rc = 11; goto done; }
    XF_Style range_style = { .direction = HB_DIRECTION_LTR, .features = feats, .count = 2 };
    if (!xf_run_shape(run, fonts, "!office!", 8, 1, 6, &range_style)) { rc = 11; goto done; }
    if (xf_run_metrics(run).count != 6 || !(glyph = xf_run_at(run, 0)) || glyph->start != 1) { rc = 12; goto done; }

    XF_Style bad_dir = { .direction = HB_DIRECTION_INVALID };
    if (shape_text(run, fonts, "abc", &bad_dir) || xf_run_metrics(run).count != 0 ||
        xf_run_caret(run, 0, &coord)) { rc = 13; goto done; }

    XF_Style ttb_ja = { .direction = HB_DIRECTION_TTB, .language = hb_language_from_string("ja", -1) };
    if (!shape_text(run, fonts, "\xe9\xaa\xa8\xe6\x98\xa5", &ttb_ja) ||
        xf_run_metrics(run).advance_y >= 0) { rc = 14; goto done; }

    XF_Style ttb_mixed = {
        .direction = HB_DIRECTION_TTB,
        .editable = true,
        .orientation = XF_ORIENT_MIXED
    };
    if (!shape_text(run, fonts, "\xe4\xb8\xadoffice\xe3\x80\x81\xe6\x96\x87", &ttb_mixed)) { rc = 32; goto done; }
    if (xf_run_metrics(run).count != 7 || !(glyph = xf_run_at(run, 2)) ||
        !(glyph->flags & XF_SIDEWAYS) || glyph->end != 7) { rc = 33; goto done; }
    if (!xf_run_bitmap(run, 2, 0, 0, &image) || !xf_run_raster(run, 2, &mask) ||
        mask.width != image.width) { rc = 34; goto done; }
    if (!xf_run_edit(run, 3, 6, "CX", 2, &stats) || !(glyph = xf_run_at(run, 1)) ||
        !(glyph->flags & XF_SIDEWAYS)) { rc = 35; goto done; }
    if (!(glyph = xf_run_at(run, 3)) || (glyph->flags & XF_SIDEWAYS)) { rc = 36; goto done; }

    XF_Style bad_orient = { .direction = HB_DIRECTION_TTB, .orientation = 3 };
    if (shape_text(run, fonts, "A", &bad_orient) || xf_run_metrics(run).count != 0) { rc = 37; goto done; }

    if (argc > 3) {
        XF_Face *source = NULL;
        if (xf_face_path(&source, argv[3], (XF_Limits){0, 0, 524288}) != XF_SOURCE_OK) { rc = 15; goto done; }
        XF_FontSet *variable = xf_fonts_create();
        hb_variation_t wght;
        if (!variable || !hb_variation_from_string("wght=900", -1, &wght)) {
            xf_fonts_destroy(variable);
            xf_face_close(source);
            rc = 16;
            goto done;
        }
        XF_FontSpec spec = { .size_26_6 = 40 * 64, .variations = &wght, .count = 1 };
        if (xf_fonts_add_face(variable, source, &spec) != XF_SOURCE_OK) {
            xf_fonts_destroy(variable);
            xf_face_close(source);
            rc = 16;
            goto done;
        }
        XF_Style ltr = { .direction = HB_DIRECTION_LTR };
        if (xf_face_close(source) || !shape_text(run, variable, "e", &ltr) ||
            xf_run_metrics(run).advance_x != 1792) {
            xf_fonts_destroy(variable);
            xf_face_close(source);
            rc = 17;
            goto done;
        }
        if (xf_face_usage(source).peak == 0) {
            xf_fonts_destroy(variable);
            xf_face_close(source);
            rc = 18;
            goto done;
        }
        xf_fonts_destroy(variable);
        if (!xf_face_close(source)) { rc = 19; goto done; }
    }

    if (argc > 4) {
        XF_FontSet *color = xf_fonts_create();
        if (!color || !xf_fonts_add_path(color, argv[4], 40)) {
            xf_fonts_destroy(color);
            rc = 21;
            goto done;
        }
        XF_Style ltr = { .direction = HB_DIRECTION_LTR };
        if (!shape_text(run, color, "\xe2\x9d\xa4", &ltr) ||
            !xf_run_bitmap(run, 0, 1, 0, &image)) {
            xf_fonts_destroy(color);
            rc = 22;
            goto done;
        }
        if (image.format != XF_BGRA || image.stride != 96 || image.pixels[1] != 255) {
            xf_fonts_destroy(color);
            rc = 23;
            goto done;
        }
        xf_fonts_destroy(color);
    }

    if (argc > 5) {
        XF_FontSet *system_fonts = xf_fonts_create();
        if (!system_fonts) { rc = 24; goto done; }
        if (xf_fonts_load_local(system_fonts, argv[5], strlen(argv[5]), 28, (XF_Limits){0}) != XF_SOURCE_OK) {
            xf_fonts_destroy(system_fonts);
            rc = 25;
            goto done;
        }
        XF_Style ltr = { .direction = HB_DIRECTION_LTR };
        if (!shape_text(run, system_fonts, "Ab", &ltr) || xf_run_metrics(run).missing != 0 ||
            !xf_run_bitmap(run, 0, 0, 0, &image)) {
            xf_fonts_destroy(system_fonts);
            rc = 26;
            goto done;
        }
        xf_fonts_destroy(system_fonts);
    }

done:
    xf_run_destroy(run);
    xf_fonts_destroy(fonts);
    return rc;
}
