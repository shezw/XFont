/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#ifndef XFONT_BROWSER_H
#define XFONT_BROWSER_H
#include "xfont_hb.h"
#include "xfont_source.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Optional ICU grapheme segmentation, independent from the pack reader.
 * Supply one directional range within a UTF-8 line. Empty script follows
 * Unicode script changes. The host resolves paragraph bidi and line breaks. */
typedef struct XF_FontSet XF_FontSet;
typedef struct XF_GlyphRun XF_GlyphRun;
typedef struct XF_Face XF_Face;
typedef struct {
    size_t input_bytes, sfnt_bytes, freetype_bytes;
} XF_Limits;
typedef struct {
    uint64_t bytes;
    void *context;
    /* Reads at most count bytes. A short read is retried. Zero means failure. */
    size_t (*read)(void *, uint64_t offset, void *dst, size_t count);
} XF_Stream;
typedef struct {
    uint32_t index; /* collection face */
    uint32_t size_26_6;
    const hb_variation_t *variations;
    unsigned count;
} XF_FontSpec;
typedef struct {
    size_t current, peak, instances; /* allocations charged to the FT library */
    uint64_t input, bytes_read;
} XF_FaceUsage;
enum { XF_ORIENT_UPRIGHT, XF_ORIENT_MIXED, XF_ORIENT_SIDEWAYS };
typedef struct {
    hb_direction_t direction;
    hb_script_t script;
    hb_language_t language;
    const hb_feature_t *features; /* global values for this style */
    unsigned count;
    bool editable;
    uint8_t orientation; /* TTB and BTT only. Zero preserves native HarfBuzz placement. */
} XF_Style;

enum {
    XF_UNSAFE_BREAK=1, XF_UNSAFE_CONCAT=2,
    XF_MISSING=4, XF_BASE_ONLY=8,
    XF_SIDEWAYS=16 /* clockwise turn already applied to placement and borrowed pixels */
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
XF_SourceStatus xf_fonts_load_path(XF_FontSet *, const char *path, uint32_t px);
/* Explicit host lookup, disabled unless built with XFONT_SYSTEM. */
XF_SourceStatus xf_fonts_load_local(XF_FontSet *,const char *name,size_t bytes,uint32_t px,XF_Limits);
/* Explicit sources. Memory/stream bytes and context are borrowed until close.
 * A path opens a private random-access file. The source can back independently
 * sized instances with distinct variation coordinates. Close sets first. */
XF_SourceStatus xf_face_memory(XF_Face **,const void *,size_t,XF_Limits);
XF_SourceStatus xf_face_stream(XF_Face **,XF_Stream,XF_Limits);
XF_SourceStatus xf_face_path(XF_Face **,const char *,XF_Limits);
bool xf_face_close(XF_Face *); /* false while any attached set is alive */
XF_FaceUsage xf_face_usage(const XF_Face *);
XF_SourceStatus xf_fonts_add_face(XF_FontSet *,XF_Face *,const XF_FontSpec *);
XF_GlyphRun *xf_run_create(void);
void xf_run_destroy(XF_GlyphRun *);
void xf_run_trim(XF_GlyphRun *); /* clear and release scratch and results */

/* All offsets are UTF-8 bytes relative to line[0]. Reject malformed UTF-8
 * and ranges that cut a grapheme. Errors clear output. A successful run
 * may include .notdef. Metrics count missing/degraded source clusters. */
bool xf_run_shape(XF_GlyphRun *, XF_FontSet *, const char *line, size_t bytes,
                  size_t start, size_t length, const XF_Style *);
/* Only a complete line shaped with editable=true retains the text and style.
 * Replace a UTF-8 byte range. Invalid input leaves the previous run intact.
 * Shaped bytes counts work submitted to the main shaper, including retries. */
typedef struct { size_t shaped_bytes, reused_glyphs; } XF_EditStats;
bool xf_run_edit(XF_GlyphRun *, size_t start, size_t remove_bytes,
                 const char *insert, size_t insert_bytes, XF_EditStats *);
XF_Metrics xf_run_metrics(const XF_GlyphRun *);
const XF_Position *xf_run_at(const XF_GlyphRun *, size_t visual_index);
bool xf_run_raster(const XF_GlyphRun *, size_t visual_index, XF_Glyph *);
typedef enum { XF_A8=1, XF_BGRA=4 } XF_PixelFormat;
typedef struct {
    const uint8_t *pixels;
    size_t width, height, stride;
    int32_t left, top;
    XF_PixelFormat format;
} XF_Bitmap;
/* Borrowed until the next use of the same face. Palette 0 is the default.
 * foreground is 0xRRGGBB for CPAL foreground layers. BGRA is premultiplied. */
bool xf_run_bitmap(const XF_GlyphRun *, size_t visual_index, uint16_t palette,
                   uint32_t foreground, XF_Bitmap *);
/* The inline coordinate grows right/down from the visual origin, in 26.6.
 * Caret stops are grapheme boundaries, including inside ligatures. */
bool xf_run_caret(const XF_GlyphRun *, uint32_t byte, int64_t *coordinate);
bool xf_run_hit(const XF_GlyphRun *, int64_t coordinate, uint32_t *byte);

#ifdef __cplusplus
}
#endif
#endif
