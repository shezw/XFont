/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#ifndef XFONT_BROWSER_H
#define XFONT_BROWSER_H
#include "xfont_hb.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Optional ICU grapheme segmentation, independent from the pack reader.
 * Supply one directional range within a UTF-8 line. Empty script follows
 * Unicode script changes. The host resolves paragraph bidi and line breaks. */
typedef struct XF_FontSet XF_FontSet;
typedef struct XF_GlyphRun XF_GlyphRun;
typedef struct {
    hb_direction_t direction;
    hb_script_t script;
    hb_language_t language;
    const hb_feature_t *features; /* global values for this style */
    unsigned count;
    bool editable;
} XF_Style;

enum {
    XF_UNSAFE_BREAK=1, XF_UNSAFE_CONCAT=2,
    XF_MISSING=4, XF_BASE_ONLY=8
};
typedef struct {
    uint32_t face, id, start, end, flags;
    int32_t advance_x, advance_y, offset_x, offset_y;
} XF_Position;
typedef struct {
    size_t count, missing, degraded;
    int64_t advance_x, advance_y;
    int32_t ascent, descent, line_height;
} XF_Metrics;

/* A set owns faces added by path, and borrows faces added by reference.
 * Keep set and faces alive and unchanged through the last raster call.
 * Positions and carets are independent of the faces after shaping. */
XF_FontSet *xf_fonts_create(void);
void xf_fonts_destroy(XF_FontSet *);
bool xf_fonts_add(XF_FontSet *, XF_HB *face);
bool xf_fonts_add_path(XF_FontSet *, const char *path, uint32_t px);
XF_GlyphRun *xf_run_create(void);
void xf_run_destroy(XF_GlyphRun *);
void xf_run_trim(XF_GlyphRun *); /* clear and release scratch and results */

/* All offsets are UTF-8 bytes relative to line[0]. Reject malformed UTF-8
 * and ranges that cut a grapheme. Errors clear output. A successful run
 * may include .notdef. Metrics count missing/degraded source clusters. */
bool xf_run_shape(XF_GlyphRun *, XF_FontSet *, const char *line, size_t bytes,
                  size_t start, size_t length, const XF_Style *);
XF_Metrics xf_run_metrics(const XF_GlyphRun *);
const XF_Position *xf_run_at(const XF_GlyphRun *, size_t visual_index);
bool xf_run_raster(const XF_GlyphRun *, size_t visual_index, XF_Glyph *);
/* The inline coordinate grows right/down from the visual origin, in 26.6.
 * Caret stops are grapheme boundaries, including inside ligatures. */
bool xf_run_caret(const XF_GlyphRun *, uint32_t byte, int64_t *coordinate);
bool xf_run_hit(const XF_GlyphRun *, int64_t coordinate, uint32_t *byte);

#ifdef __cplusplus
}
#endif
#endif
