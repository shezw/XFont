#ifndef XFONT_H
#define XFONT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Initialize with xf_open. Never modify the backing bytes or these handles.
 * Each successful lookup borrows the original pack, independent of the font handle. */
typedef struct {
    const uint8_t *data;
    size_t length;
    int32_t size, ascent, descent, line_height;
} XF_Font;
typedef struct {
    const uint8_t *data;
    size_t length, glyphs, first, count;
    int32_t advance;
    bool rtl;
} XF_Run;
typedef struct {
    uint32_t id, cluster;
    int32_t advance, offset_x, offset_y, left, top;
    size_t width, height;
    const uint8_t *mask;
} XF_Glyph;

/* Horizontal run. Metrics, advances and offsets are signed 26.6, Y up.
 * size, bitmap bearings, width and height are pixels. cluster is a UTF-8 byte index.
 * mask is top-down A8, stride = width. A space can have no pixels. */
bool xf_open(XF_Font *font, const void *bytes, size_t length);
bool xf_lookup(const XF_Font *font, const char *text, size_t bytes, XF_Run *run);
bool xf_glyph(const XF_Run *run, size_t index, XF_Glyph *glyph);
/* Independent printable ASCII cells for clocks and counters. Ignore output on failure. */
bool xf_cells(const XF_Font *font, const char *text, size_t bytes,
              XF_Glyph *output, size_t capacity);

#ifdef __cplusplus
}
#endif
#endif
