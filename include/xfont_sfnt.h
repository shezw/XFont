/* XFont | X F O N T | 2026-12-30
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#ifndef XFONT_SFNT_H
#define XFONT_SFNT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define XF_TAG(a, b, c, d) \
    (((uint32_t)(uint8_t)(a) << 24) | ((uint32_t)(uint8_t)(b) << 16) | \
     ((uint32_t)(uint8_t)(c) << 8) | (uint32_t)(uint8_t)(d))

typedef enum {
    XF_SFNT_OK = 0,
    XF_SFNT_ERR_INVALID,
    XF_SFNT_ERR_CORRUPT,
    XF_SFNT_ERR_UNSUPPORTED,
    XF_SFNT_ERR_LIMIT,
    XF_SFNT_ERR_NOMEM,
    XF_SFNT_ERR_IO,
    XF_SFNT_ERR_NOT_FOUND
} XF_SfntStatus;

typedef struct {
    void *user;
    void *(*alloc)(void *user, size_t bytes);
    void *(*realloc_fn)(void *user, void *ptr, size_t old_bytes, size_t new_bytes);
    void (*free_fn)(void *user, void *ptr);
} XF_SfntAlloc;

typedef struct {
    void *user;
    uint64_t size;
    XF_SfntStatus (*read_at)(void *user, uint64_t offset, void *dst, size_t count, size_t *got);
    const uint8_t *memory;
} XF_SfntStream;

typedef struct {
    void *user;
    XF_SfntStatus (*zlib_inflate)(void *user, const uint8_t *src, size_t src_len,
                                  uint8_t *dst, size_t dst_len);
    XF_SfntStatus (*brotli_decompress)(void *user, const uint8_t *src, size_t src_len,
                                       uint8_t *dst, size_t *inout_dst_len);
    XF_SfntStatus (*png_decode_argb32)(void *user, const uint8_t *src, size_t src_len,
                                       uint32_t **out_pixels, uint32_t *out_w, uint32_t *out_h);
} XF_SfntDecompress;

typedef struct XF_SfntFace XF_SfntFace;

enum {
    XF_STYLE_BOLD   = 1u << 0,
    XF_STYLE_ITALIC = 1u << 1
};

typedef struct {
    uint16_t units_per_em;
    uint32_t num_glyphs;
    int16_t ascender;
    int16_t descender;
    int16_t height;
    uint16_t max_advance_width;
    int16_t bbox_xmin, bbox_ymin, bbox_xmax, bbox_ymax;
    uint32_t style_flags;
    bool has_kerning;
    bool is_cff;
    bool has_color;
    bool has_os2;
    uint16_t os2_version;
    int16_t os2_sx_height;
    int16_t os2_s_cap_height;
    int16_t os2_x_avg_char_width;
    int16_t os2_typo_ascender;
    int16_t os2_typo_descender;
    int16_t os2_typo_line_gap;
    uint16_t os2_win_ascent;
    uint16_t os2_win_descent;
    uint16_t os2_us_weight_class;
    uint16_t axis_count;
} XF_SfntFaceInfo;

typedef struct {
    uint32_t tag;
    float value;
} XF_SfntVariation;

typedef struct {
    int32_t hori_advance;
    int32_t hori_bearing_x;
    int32_t hori_bearing_y;
    int32_t width;
    int32_t height;
    int32_t bbox_xmin, bbox_ymin, bbox_xmax, bbox_ymax;
    bool has_outline;
} XF_SfntGlyphMetrics;

typedef enum {
    XF_PATH_MOVE = 0,
    XF_PATH_LINE = 1,
    XF_PATH_QUAD = 2,
    XF_PATH_CUBIC = 3,
    XF_PATH_CLOSE = 4
} XF_PathVerb;

typedef struct {
    uint8_t verb;
    float pts[6];
} XF_OutlineOp;

typedef struct {
    XF_OutlineOp *ops;
    size_t count;
    size_t capacity;
    float xmin, ymin, xmax, ymax;
    bool has_bounds;
} XF_SfntOutline;

typedef struct {
    uint8_t *pixels;       /* A8 mask or native premultiplied ARGB32 (4 bytes/px when is_bgra) */
    uint32_t width;
    uint32_t height;
    int32_t stride;        /* byte stride */
    int32_t left;
    int32_t top;
    bool is_bgra;
} XF_SfntBitmap;

typedef struct {
    uint32_t tag;
    uint32_t value;
    uint32_t start;
    uint32_t end;
} XF_SfntFeature;

typedef struct {
    uint32_t glyph_id;
    uint32_t cluster;
    int32_t x_advance;     /* 26.6 at scale_26_6 */
    int32_t y_advance;     /* 26.6 */
    int32_t x_offset;      /* 26.6 */
    int32_t y_offset;      /* 26.6, Y up */
} XF_ShapedGlyph;

typedef enum {
    XF_BOT_FLAG = 1u << 0,
    XF_EOT_FLAG = 1u << 1
} XF_ShapeFlags;

/* Open, inspect, and close an SFNT/TTC/CFF/WOFF/WOFF2 face.
 * Keeps table directory + header metadata only; cmap/hmtx/GSUB/GPOS/outlines load on demand. */
XF_SfntStatus xf_sfnt_open(const XF_SfntStream *stream, uint32_t face_index,
                           uint64_t max_sfnt_bytes, const XF_SfntAlloc *alloc,
                           const XF_SfntDecompress *decompress, XF_SfntFace **out);
void xf_sfnt_close(XF_SfntFace *face);
void xf_sfnt_info(const XF_SfntFace *face, XF_SfntFaceInfo *out);

/* Optional OpenType variation coordinates in design space (fvar/avar/gvar/HVAR). */
XF_SfntStatus xf_sfnt_set_variations(XF_SfntFace *face, const XF_SfntVariation *coords, size_t count);

/* Optional codepoint allowlist filter for @font-face unicode-range. */
typedef bool (*XF_CodepointFilter)(void *user, uint32_t codepoint);
void xf_sfnt_set_filter(XF_SfntFace *face, XF_CodepointFilter filter, void *user);

/* Nominal & UVS cmap lookup (selector == 0 for nominal). Sets *out_gid = 0 when missing. */
XF_SfntStatus xf_sfnt_glyph_index(XF_SfntFace *face, uint32_t codepoint,
                                  uint32_t selector, uint32_t *out_gid);

/* Unscaled design-unit horizontal advance (fast hmtx/HVAR/CFF query without full outline). */
XF_SfntStatus xf_sfnt_glyph_advance(XF_SfntFace *face, uint32_t gid, int32_t *out_advance_fu);

/* Design-unit metrics (or 26.6 scaled metrics when size_26_6 > 0). */
XF_SfntStatus xf_sfnt_glyph_metrics(XF_SfntFace *face, uint32_t gid, int32_t size_26_6,
                                    bool load_bbox, XF_SfntGlyphMetrics *out);

/* Legacy 'kern' table format 0 pair kerning in 26.6 (or design units if size_26_6 <= 0). */
XF_SfntStatus xf_sfnt_kern_pair(XF_SfntFace *face, uint32_t left_gid, uint32_t right_gid,
                                int32_t size_26_6, int32_t *out_kern);

/* Horizontal OpenType 'BASE' baseline query in 26.6 at size_26_6. Returns XF_SFNT_ERR_NOT_FOUND if absent. */
XF_SfntStatus xf_sfnt_baseline(XF_SfntFace *face, uint32_t baseline_tag, uint32_t script_tag,
                               int32_t size_26_6, int32_t *out_pos_26_6);

/* Outline extraction in design units (Y up), synthetic emboldening, and Roman rasterization. */
XF_SfntStatus xf_sfnt_load_outline(XF_SfntFace *face, uint32_t gid, XF_SfntOutline *out);
void xf_sfnt_free_outline(XF_SfntFace *face, XF_SfntOutline *outline);
void xf_sfnt_embolden_outline(XF_SfntOutline *outline, float x_strength, float y_strength);

/* Render glyph at size_26_6 (e.g. 24*64 = 1536 for 24px) with Roman's analytical rasterizer.
 * subpixel_x_26_6 in [0, 63] shifts horizontal phase; embolden_x_26_6 > 0 applies synthetic bold. */
XF_SfntStatus xf_sfnt_render_glyph(XF_SfntFace *face, uint32_t gid, int32_t size_26_6,
                                   int32_t embolden_x_26_6, int32_t subpixel_x_26_6,
                                   bool allow_color, XF_SfntBitmap *out);
void xf_sfnt_free_bitmap(XF_SfntFace *face, XF_SfntBitmap *bitmap);

/* Zero-allocation Unicode 18.0.0 character properties. */
enum {
    XF_JT_U = 0, /* Non_Joining */
    XF_JT_R = 1, /* Right_Joining */
    XF_JT_D = 2, /* Dual_Joining */
    XF_JT_C = 3, /* Join_Causing */
    XF_JT_L = 4, /* Left_Joining */
    XF_JT_T = 5  /* Transparent */
};
bool xf_unicode_is_format_cf(uint32_t cp);
bool xf_unicode_is_mark(uint32_t cp);
bool xf_unicode_is_symbol_other(uint32_t cp);
bool xf_unicode_is_upright(uint32_t cp);
uint8_t xf_unicode_ccc(uint32_t cp);
uint8_t xf_unicode_joining_type(uint32_t cp);
uint32_t xf_unicode_script_tag(uint32_t cp);
uint32_t xf_unicode_mirror(uint32_t cp);
bool xf_unicode_compose(uint32_t a, uint32_t b, uint32_t *out);
uint8_t xf_unicode_deva_cat(uint32_t cp);

#ifndef XFONT_LITE
/* OpenType GDEF LigatureCaretList query in 26.6 at size_26_6.
 * Returns total carets available for `gid`; writes up to `*inout_count` positions starting at `start_offset`. */
XF_SfntStatus xf_sfnt_ligature_carets(XF_SfntFace *face, uint32_t gid, int32_t size_26_6,
                                      uint32_t start_offset, uint32_t *inout_count,
                                      int32_t *out_carets_26_6, uint32_t *out_total);

/* Pure-C11 OpenType GDEF/GSUB/GPOS shaper over UTF-32 context `text[0..context_len)`.
 * Shapes the slice `[item_offset, item_offset + item_len)` using surrounding context for joining.
 * Cluster indices in `out_glyphs` are relative to `0` (`item_offset + relative` == index in `text`,
 * matching hb_buffer_add_utf32 where cluster equals the index passed into `text`!).
 * Note: `out_glyphs` is allocated via face's allocator; free with `xf_sfnt_free_shaped`. */
XF_SfntStatus xf_sfnt_shape32(XF_SfntFace *face, int32_t size_26_6,
                              const uint32_t *text, size_t context_len,
                              size_t item_offset, size_t item_len,
                              bool rtl, uint32_t script_tag, const char *lang,
                              uint32_t flags,
                              const XF_SfntFeature *features, size_t feature_count,
                              XF_ShapedGlyph **out_glyphs, size_t *out_count);
void xf_sfnt_free_shaped(XF_SfntFace *face, XF_ShapedGlyph *glyphs);
#endif /* !XFONT_LITE */

#ifdef __cplusplus
}
#endif
#endif
