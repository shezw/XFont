/* XFont | X F O N T | 2026-12-30
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
 * Standalone unit tests for the freestanding C11 XFP1 pack reader. */
#include "xfont.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { \
    if (!(x)) { \
        fprintf(stderr, "%s:%d: FAIL: %s\n", __FILE__, __LINE__, #x); \
        exit(1); \
    } \
} while (0)

/* One hand-built 1x1 glyph for "7", no host tools or fonts required. */
static void fixture(uint8_t b[68]) {
    memset(b, 0, 68);
    b[0] = 88; b[1] = 70; b[2] = 80; b[3] = 49; b[4] = 68;
    b[8] = 8; b[10] = 1; b[12] = 1; b[17] = 1; b[18] = 192; b[19] = 255; b[21] = 2;
    b[24] = 56; b[28] = 1; b[30] = 1; b[32] = 57; b[36] = 64;
    b[40] = 2; b[42] = 1; b[44] = 1; b[46] = 255; b[47] = 255; b[48] = 1; b[52] = 67;
    b[56] = 55; b[61] = 64; b[63] = 224; b[64] = 255; b[67] = 143;
}

static void test_valid_pack(void) {
    uint8_t raw[69];
    uint8_t *b = raw + 1; /* deliberately unaligned */
    fixture(b);

    XF_Font font;
    XF_Run run;
    XF_Glyph g;
    CHECK(xf_open(&font, b, 68));
    CHECK(font.size == 8 && font.ascent == 256 &&
          font.descent == -64 && font.line_height == 512);
    CHECK(xf_lookup(&font, "7", 1, &run) && run.count == 1 &&
          run.advance == 64 && !run.rtl);
    CHECK(xf_glyph(&run, 0, &g) && !xf_glyph(&run, 1, &g));
    CHECK(g.id == 2 && g.cluster == 0 && g.advance == 64 &&
          g.offset_x == -32 && g.offset_y == 0);
    CHECK(g.left == -1 && g.top == 1 && g.width == 1 && g.height == 1 &&
          g.mask && g.mask[0] == 143);
    CHECK(!xf_lookup(&font, "77", 2, &run) && run.count == 0 && !xf_glyph(&run, 0, &g));

    XF_Glyph cells[3];
    CHECK(xf_cells(&font, "777", 3, cells, 3) &&
          cells[2].cluster == 2 && cells[2].mask == g.mask);
    CHECK(xf_cells(&font, "", 0, cells, 3));
    CHECK(!xf_cells(&font, "78", 2, cells, 3) &&
          !xf_cells(&font, "7777", 4, cells, 3));
    CHECK(!xf_cells(&font, "\xe4\xb8\x83", 3, cells, 3)); /* non-ASCII rejected */
    CHECK(!xf_cells(NULL, "7", 1, cells, 3));
    CHECK(!xf_cells(&font, NULL, 1, cells, 3));
    CHECK(!xf_cells(&font, "7", 1, NULL, 3));
}

static void test_corrupt_pack(void) {
    uint8_t b[68];
    fixture(b);

    XF_Font font;
    XF_Run run;
    CHECK(!xf_open(NULL, b, 68));
    CHECK(!xf_open(&font, NULL, 68) && font.data == NULL && font.size == 0);
    CHECK(xf_open(&font, b, 68));
    for (size_t i = 0; i < 68; ++i) {
        CHECK(!xf_open(&font, b, i));
    }
    CHECK(!xf_lookup(&font, "7", 1, &run) && font.size == 0 && font.data == NULL);

    static const size_t bad[14] = {0, 4, 10, 12, 24, 28, 30, 32, 36, 44, 52, 57, 59, 61};
    for (size_t i = 0; i < 14; ++i) {
        size_t at = bad[i];
        uint8_t prev = b[at];
        b[at] = 255;
        CHECK(!xf_open(&font, b, 68));
        b[at] = prev;
    }
    CHECK(xf_open(&font, b, 68));
    CHECK(!xf_lookup(&font, "7", 1, NULL));
    CHECK(!xf_lookup(&font, "", 0, &run));
    CHECK(!xf_glyph(&run, 0, NULL));
}

int main(void) {
    test_valid_pack();
    test_corrupt_pack();
    puts("xfont unit tests passed");
    return 0;
}
