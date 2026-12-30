/* XFont | X F O N T | 2026-12-30
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#ifndef XF_SFNT_INTERNAL_H
#define XF_SFNT_INTERNAL_H

#include "xfont_sfnt.h"
#include "sfnt_bytes.h"
#include <limits.h>
#include <string.h>

static inline int16_t read_i16(const uint8_t *p) {
    return (int16_t)read16(p);
}

static inline int32_t read_i32(const uint8_t *p) {
    return (int32_t)read32(p);
}

typedef struct {
    uint32_t tag;
    uint32_t offset;
    uint32_t length;
} XF_SfntTableEntry;

typedef struct {
    uint32_t offset;       /* offset of INDEX in CFF data (relative to cff_offset) */
    uint32_t count;
    uint8_t off_size;
    uint32_t offsets_pos;  /* offset of offset array in CFF data */
    uint32_t data_pos;     /* offset of data bytes (1-based index -> data_pos - 1) */
    uint32_t last_off;     /* value of offsets[count] (>= 1) */
} XF_CffIndex;

typedef struct {
    int32_t default_width_x;
    int32_t nominal_width_x;
    uint32_t private_offset;
    uint32_t private_size;
    bool has_local_subrs;
    XF_CffIndex local_subrs;
} XF_CffFontDict;

typedef struct {
    uint32_t tag;
    float min_val;
    float def_val;
    float max_val;
} XF_VarAxis;

enum {
    XF_TBL_OWN_CMAP = 1u << 0,
    XF_TBL_OWN_HMTX = 1u << 1,
    XF_TBL_OWN_HVAR = 1u << 2,
    XF_TBL_OWN_KERN = 1u << 3,
    XF_TBL_OWN_BASE = 1u << 4,
    XF_TBL_OWN_COLR = 1u << 5,
    XF_TBL_OWN_CPAL = 1u << 6,
    XF_TBL_OWN_CBLC = 1u << 7,
    XF_TBL_OWN_GDEF = 1u << 8,
    XF_TBL_OWN_GSUB = 1u << 9,
    XF_TBL_OWN_GPOS = 1u << 10
};

#ifndef XFONT_LITE
typedef struct XF_OtCache XF_OtCache;
#endif

struct XF_SfntFace {
    XF_SfntAlloc alloc;
    XF_SfntStream stream;
    XF_SfntDecompress decompress;

    /* Owned decoded SFNT image when source was WOFF1 or WOFF2. */
    uint8_t *owned_sfnt;
    size_t owned_sfnt_size;

    XF_CodepointFilter filter;
    void *filter_user;

    XF_SfntFaceInfo info;
    uint16_t index_to_loc_format;
    uint16_t number_of_hmetrics;

    XF_SfntTableEntry *tables;
    uint16_t num_tables;

    /* Standalone or embedded CFF metadata (lightweight headers only). */
    bool raw_cff;
    uint32_t cff_offset;
    uint32_t cff_length;
    XF_CffIndex cff_charstrings;
    XF_CffIndex cff_global_subrs;
    XF_CffFontDict cff_top_fd;
    XF_CffFontDict *cff_fd_array;
    uint16_t cff_fd_count;
    uint32_t cff_fdselect_off;
    uint32_t cff_charset_off;
    bool cff_is_cid;

    /* Variable font axes & normalized [-1, 1] F2Dot14 coordinates. */
    XF_VarAxis *axes;
    int16_t *norm_coords;
    uint16_t axis_count;
    bool has_active_vars;

    /* Lazily loaded tables (borrowed when backed by memory, owned on stream I/O). */
    uint32_t owned_tables;

    const uint8_t *cmap_data;
    uint32_t cmap_len;
    uint32_t cmap_sub_off;
    uint16_t cmap_sub_fmt;
    uint32_t cmap_uvs_off;
    int32_t raw_cff_ascii_gid[128];
    uint32_t ascii_gid_plus1[128];
    bool cmap_ready;

    const uint8_t *hmtx_data;
    uint32_t hmtx_len;
    const uint8_t *hvar_data;
    uint32_t hvar_len;
    bool hmtx_ready;

    const uint8_t *kern_data;
    uint32_t kern_len;
    bool kern_ready;

    const uint8_t *base_data;
    uint32_t base_len;
    bool base_ready;

    const uint8_t *colr_data;
    uint32_t colr_len;
    const uint8_t *cpal_data;
    uint32_t cpal_len;
    bool colr_ready;

    const uint8_t *cblc_data;
    uint32_t cblc_len;
    bool cblc_ready;

#ifndef XFONT_LITE
    const uint8_t *gdef_data;
    uint32_t gdef_len;
    const uint8_t *gsub_data;
    uint32_t gsub_len;
    const uint8_t *gpos_data;
    uint32_t gpos_len;
    bool ot_ready;
    XF_OtCache *ot_cache;
#endif
};

void *xf_alloc(const XF_SfntAlloc *a, size_t bytes);
void *xf_realloc(const XF_SfntAlloc *a, void *ptr, size_t old_bytes, size_t new_bytes);
void xf_free(const XF_SfntAlloc *a, void *ptr);

static inline void *xf_face_alloc(XF_SfntFace *f, size_t bytes) {
    return xf_alloc(&f->alloc, bytes);
}
static inline void *xf_face_realloc(XF_SfntFace *f, void *ptr, size_t old_b, size_t new_b) {
    return xf_realloc(&f->alloc, ptr, old_b, new_b);
}
static inline void xf_face_free(XF_SfntFace *f, void *ptr) {
    xf_free(&f->alloc, ptr);
}

/* Read exact `count` bytes at `offset` from face's backing stream or owned_sfnt. */
XF_SfntStatus xf_read_exact(XF_SfntFace *f, uint64_t offset, void *dst, size_t count);

/* Find SFNT table entry by 4-byte tag. */
const XF_SfntTableEntry *xf_find_table(const XF_SfntFace *f, uint32_t tag);

/* Allocate and read an entire SFNT table into memory, or borrow a zero-copy view. */
XF_SfntStatus xf_load_table(XF_SfntFace *f, uint32_t tag, uint8_t **out_data, uint32_t *out_len);
XF_SfntStatus xf_load_table_view(XF_SfntFace *f, uint32_t tag,
                                 const uint8_t **out_data, uint32_t *out_len, bool *out_owned);
#ifndef XFONT_LITE
void xf_ot_cache_free(XF_SfntFace *f);
#endif

/* Scale design units to 26.6 fixed point at `size_26_6`. */
int32_t xf_scale_fu_to_26_6(int32_t val_fu, int32_t size_26_6, uint16_t upem);

/* Outline builder helpers. High bit of capacity marks caller-owned stack storage. */
#define XF_OUTLINE_STACK_BIT ((SIZE_MAX >> 1) + 1u)

static inline void xf_outline_reset(XF_SfntOutline *o) {
    if (o->capacity & XF_OUTLINE_STACK_BIT) {
        o->count = 0u;
        o->xmin = o->ymin = o->xmax = o->ymax = 0.0f;
        o->has_bounds = false;
    } else {
        *o = (XF_SfntOutline){0};
    }
}

XF_SfntStatus xf_outline_push(XF_SfntFace *f, XF_SfntOutline *o, XF_PathVerb verb,
                              float p0, float p1, float p2, float p3, float p4, float p5);
void xf_outline_compute_bounds(XF_SfntOutline *o);
XF_SfntStatus xf_sfnt_load_outline_into(XF_SfntFace *face, uint32_t gid, XF_SfntOutline *out);

/* TrueType glyf/gvar loader (sfnt_glyf.c). */
XF_SfntStatus xf_glyf_load_outline(XF_SfntFace *f, uint32_t gid, XF_SfntOutline *out,
                                   int16_t *out_bbox, bool *out_empty);
XF_SfntStatus xf_glyf_load_bbox(XF_SfntFace *f, uint32_t gid, int16_t out_bbox[4], bool *out_empty);

/* CFF Type 2 CharString loader (sfnt_cff.c). */
XF_SfntStatus xf_cff_init(XF_SfntFace *f, uint32_t cff_offset, uint32_t cff_length, bool raw_cff);
XF_SfntStatus xf_cff_build_raw_cmap(XF_SfntFace *f);
XF_SfntStatus xf_cff_load_outline(XF_SfntFace *f, uint32_t gid, XF_SfntOutline *out,
                                  int32_t *out_width_fu, bool width_only);
XF_SfntStatus xf_cff_index_parse(XF_SfntFace *f, uint32_t cff_base, uint32_t cff_len,
                                 uint32_t pos, XF_CffIndex *out, uint32_t *out_next_pos);
XF_SfntStatus xf_cff_index_item(XF_SfntFace *f, uint32_t cff_base, const XF_CffIndex *idx,
                                uint32_t item, uint32_t *out_off, uint32_t *out_len);

/* Variation store delta evaluation (sfnt_core.c). */
XF_SfntStatus xf_varstore_delta(const uint8_t *store, uint32_t store_len,
                                uint16_t outer_idx, uint16_t inner_idx,
                                const int16_t *coords, uint16_t coord_count,
                                int32_t *out_delta);

#endif
