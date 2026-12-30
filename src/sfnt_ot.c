/* XFont | X F O N T | 2026-12-30
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "sfnt_internal.h"

#ifndef XFONT_LITE

enum {
    OT_LOOKUP_RTL             = 0x0001u,
    OT_LOOKUP_IGNORE_BASE     = 0x0002u,
    OT_LOOKUP_IGNORE_LIGATURE = 0x0004u,
    OT_LOOKUP_IGNORE_MARKS    = 0x0008u,
    OT_LOOKUP_MARK_FILTER_SET = 0x0010u,

    OT_MAX_RECURSION = 6,
    OT_MAX_BUFFER    = 32768
};

static XF_SfntStatus ensure_ot(XF_SfntFace *f) {
    if (f->ot_ready) return XF_SFNT_OK;
    if (f->raw_cff) {
        f->ot_ready = true;
        return XF_SFNT_OK;
    }
    const uint8_t *gdef = NULL, *gsub = NULL, *gpos = NULL;
    uint32_t gdef_l = 0, gsub_l = 0, gpos_l = 0;
    bool gdef_own = false, gsub_own = false, gpos_own = false;

    XF_SfntStatus st = xf_load_table_view(f, XF_TAG('G','D','E','F'), &gdef, &gdef_l, &gdef_own);
    if (st != XF_SFNT_OK && st != XF_SFNT_ERR_NOT_FOUND) return st;

    st = xf_load_table_view(f, XF_TAG('G','S','U','B'), &gsub, &gsub_l, &gsub_own);
    if (st != XF_SFNT_OK && st != XF_SFNT_ERR_NOT_FOUND) {
        if (gdef_own) xf_face_free(f, (void *)gdef);
        return st;
    }

    st = xf_load_table_view(f, XF_TAG('G','P','O','S'), &gpos, &gpos_l, &gpos_own);
    if (st != XF_SFNT_OK && st != XF_SFNT_ERR_NOT_FOUND) {
        if (gsub_own) xf_face_free(f, (void *)gsub);
        if (gdef_own) xf_face_free(f, (void *)gdef);
        return st;
    }

    f->gdef_data = gdef; f->gdef_len = gdef_l;
    f->gsub_data = gsub; f->gsub_len = gsub_l;
    f->gpos_data = gpos; f->gpos_len = gpos_l;
    if (gdef_own) f->owned_tables |= XF_TBL_OWN_GDEF;
    if (gsub_own) f->owned_tables |= XF_TBL_OWN_GSUB;
    if (gpos_own) f->owned_tables |= XF_TBL_OWN_GPOS;
    f->ot_ready = true;
    return XF_SFNT_OK;
}

/* --- OpenType Coverage & ClassDef --- */
static int ot_coverage(const uint8_t *tbl, uint32_t tbl_len, uint32_t cov_off, uint32_t gid) {
    if (gid > 0xFFFFu || cov_off + 4u > tbl_len) return -1;
    const uint8_t *p = tbl + cov_off;
    uint32_t rem = tbl_len - cov_off;
    uint16_t fmt = read16(p);
    if (fmt == 1u) {
        uint16_t cnt = read16(p + 2);
        if (4u + (uint32_t)cnt * 2u > rem) return -1;
        uint16_t lo = 0, hi = cnt;
        while (lo < hi) {
            uint16_t mid = (uint16_t)(lo + (hi - lo) / 2u);
            uint16_t g = read16(p + 4u + (size_t)mid * 2u);
            if (gid < g) hi = mid;
            else if (gid > g) lo = (uint16_t)(mid + 1u);
            else return (int)mid;
        }
        return -1;
    }
    if (fmt == 2u) {
        uint16_t rcnt = read16(p + 2);
        if (4u + (uint32_t)rcnt * 6u > rem) return -1;
        uint16_t lo = 0, hi = rcnt;
        while (lo < hi) {
            uint16_t mid = (uint16_t)(lo + (hi - lo) / 2u);
            const uint8_t *r = p + 4u + (size_t)mid * 6u;
            uint16_t s = read16(r), e = read16(r + 2);
            if (gid < s) hi = mid;
            else if (gid > e) lo = (uint16_t)(mid + 1u);
            else return (int)(read16(r + 4) + (gid - s));
        }
        return -1;
    }
    return -1;
}

static uint16_t ot_classdef(const uint8_t *tbl, uint32_t tbl_len, uint32_t cd_off, uint32_t gid) {
    if (gid > 0xFFFFu || cd_off + 4u > tbl_len) return 0u;
    const uint8_t *p = tbl + cd_off;
    uint32_t rem = tbl_len - cd_off;
    uint16_t fmt = read16(p);
    if (fmt == 1u) {
        if (rem < 6u) return 0u;
        uint16_t start_g = read16(p + 2), cnt = read16(p + 4);
        if (gid < start_g || gid >= (uint32_t)start_g + cnt || 6u + (uint32_t)cnt * 2u > rem) return 0u;
        return read16(p + 6u + (size_t)(gid - start_g) * 2u);
    }
    if (fmt == 2u) {
        uint16_t rcnt = read16(p + 2);
        if (4u + (uint32_t)rcnt * 6u > rem) return 0u;
        uint16_t lo = 0, hi = rcnt;
        while (lo < hi) {
            uint16_t mid = (uint16_t)(lo + (hi - lo) / 2u);
            const uint8_t *r = p + 4u + (size_t)mid * 6u;
            uint16_t s = read16(r), e = read16(r + 2);
            if (gid < s) hi = mid;
            else if (gid > e) lo = (uint16_t)(mid + 1u);
            else return read16(r + 4);
        }
        return 0u;
    }
    return 0u;
}

/* --- GDEF Helpers --- */
static uint16_t gdef_glyph_class(const XF_SfntFace *f, uint32_t gid) {
    if (!f->gdef_data || f->gdef_len < 12u || read16(f->gdef_data) != 1u) return 0u;
    uint16_t gc_off = read16(f->gdef_data + 4);
    return gc_off ? ot_classdef(f->gdef_data, f->gdef_len, gc_off, gid) : 0u;
}

static uint16_t gdef_mark_attach_class(const XF_SfntFace *f, uint32_t gid) {
    if (!f->gdef_data || f->gdef_len < 12u || read16(f->gdef_data) != 1u) return 0u;
    uint16_t mc_off = read16(f->gdef_data + 10);
    return mc_off ? ot_classdef(f->gdef_data, f->gdef_len, mc_off, gid) : 0u;
}

static bool gdef_in_mark_set(const XF_SfntFace *f, uint16_t set_idx, uint32_t gid) {
    if (!f->gdef_data || f->gdef_len < 14u || read16(f->gdef_data) != 1u ||
        read16(f->gdef_data + 2) < 2u) {
        return false;
    }
    uint16_t mgs_off = read16(f->gdef_data + 12);
    if (!mgs_off || (uint32_t)mgs_off + 4u > f->gdef_len) return false;
    const uint8_t *mgs = f->gdef_data + mgs_off;
    uint32_t rem = f->gdef_len - mgs_off;
    if (read16(mgs) != 1u) return false;
    uint16_t cnt = read16(mgs + 2);
    if (set_idx >= cnt || 4u + (uint32_t)cnt * 4u > rem) return false;
    uint32_t cov_off = read32(mgs + 4u + (size_t)set_idx * 4u);
    return cov_off && ot_coverage(f->gdef_data, f->gdef_len, mgs_off + cov_off, gid) >= 0;
}

static int32_t gdef_var_delta(const XF_SfntFace *f, uint32_t dev_off_in_tbl,
                              const uint8_t *tbl, uint32_t tbl_len) {
    if (!f->has_active_vars || !dev_off_in_tbl || dev_off_in_tbl + 6u > tbl_len) return 0;
    if (read16(tbl + dev_off_in_tbl + 4u) != 0x8000u) return 0;
    if (!f->gdef_data || f->gdef_len < 18u || read16(f->gdef_data) != 1u ||
        read16(f->gdef_data + 2) < 3u) {
        return 0;
    }
    uint32_t store_off = read32(f->gdef_data + 14);
    if (!store_off || store_off >= f->gdef_len) return 0;
    uint16_t outer = read16(tbl + dev_off_in_tbl);
    uint16_t inner = read16(tbl + dev_off_in_tbl + 2u);
    int32_t delta = 0;
    (void)xf_varstore_delta(f->gdef_data + store_off, f->gdef_len - store_off,
                            outer, inner, f->norm_coords, f->axis_count, &delta);
    return delta;
}

XF_SfntStatus xf_sfnt_ligature_carets(XF_SfntFace *face, uint32_t gid, int32_t size_26_6,
                                      uint32_t start_offset, uint32_t *inout_count,
                                      int32_t *out_carets_26_6, uint32_t *out_total) {
    if (out_total) *out_total = 0u;
    if (!face) return XF_SFNT_ERR_INVALID;
    XF_SfntStatus st = ensure_ot(face);
    if (st != XF_SFNT_OK) {
        if (inout_count) *inout_count = 0u;
        return st;
    }
    if (!face->gdef_data || face->gdef_len < 12u || read16(face->gdef_data) != 1u) {
        if (inout_count) *inout_count = 0u;
        return XF_SFNT_OK;
    }
    uint16_t lc_off = read16(face->gdef_data + 8);
    if (!lc_off || (uint32_t)lc_off + 4u > face->gdef_len) {
        if (inout_count) *inout_count = 0u;
        return XF_SFNT_OK;
    }
    uint16_t cov_rel = read16(face->gdef_data + lc_off);
    uint16_t lg_cnt  = read16(face->gdef_data + lc_off + 2u);
    if ((uint32_t)lc_off + 4u + (uint32_t)lg_cnt * 2u > face->gdef_len) {
        if (inout_count) *inout_count = 0u;
        return XF_SFNT_OK;
    }
    int cidx = ot_coverage(face->gdef_data, face->gdef_len, (uint32_t)lc_off + cov_rel, gid);
    if (cidx < 0 || (uint32_t)cidx >= lg_cnt) {
        if (inout_count) *inout_count = 0u;
        return XF_SFNT_OK;
    }
    uint32_t lg_off = (uint32_t)lc_off + read16(face->gdef_data + lc_off + 4u + (size_t)cidx * 2u);
    if (lg_off + 2u > face->gdef_len) {
        if (inout_count) *inout_count = 0u;
        return XF_SFNT_OK;
    }
    uint16_t ccnt = read16(face->gdef_data + lg_off);
    if (lg_off + 2u + (uint32_t)ccnt * 2u > face->gdef_len) {
        if (inout_count) *inout_count = 0u;
        return XF_SFNT_OK;
    }
    if (out_total) *out_total = ccnt;
    if (inout_count) {
        uint32_t req = *inout_count;
        uint32_t written = 0u;
        for (uint32_t i = start_offset; i < ccnt && written < req; ++i) {
            uint32_t cv_off = lg_off + read16(face->gdef_data + lg_off + 2u + (size_t)i * 2u);
            int32_t coord_fu = 0;
            if (cv_off + 4u <= face->gdef_len) {
                uint16_t cfmt = read16(face->gdef_data + cv_off);
                if (cfmt == 1u || cfmt == 3u) {
                    coord_fu = read_i16(face->gdef_data + cv_off + 2u);
                    if (cfmt == 3u && cv_off + 6u <= face->gdef_len) {
                        uint16_t doff = read16(face->gdef_data + cv_off + 4u);
                        if (doff) coord_fu += gdef_var_delta(face, cv_off + doff, face->gdef_data, face->gdef_len);
                    }
                }
            }
            if (out_carets_26_6) {
                out_carets_26_6[written] = (size_26_6 > 0)
                    ? xf_scale_fu_to_26_6(coord_fu, size_26_6, face->info.units_per_em)
                    : coord_fu;
            }
            ++written;
        }
        *inout_count = written;
    }
    return XF_SFNT_OK;
}

/* --- Shaping Buffer Representation --- */
typedef struct {
    uint32_t cp;
    uint32_t gid;
    uint32_t cluster;
    uint32_t mask;
    uint16_t gclass;      /* 1=Base, 2=Ligature, 3=Mark, 4=Component */
    uint8_t lig_id;
    uint8_t lig_comp;
    uint8_t deva_cat;     /* (InPC << 4) | InSC */
    bool is_ignorable;
    bool zero_advance;
    int32_t x_adv_fu;
    int32_t y_adv_fu;
    int32_t x_off_fu;
    int32_t y_off_fu;
    int32_t attach_to;    /* -1 or logical index of base/parent glyph */
    int32_t anchor_dx_fu;
    int32_t anchor_dy_fu;
} XF_OtGlyph;

typedef struct {
    XF_SfntFace *face;
    XF_OtGlyph *items;
    size_t len;
    size_t cap;
    uint8_t next_lig_id;
    bool on_stack;
    bool oom;
} XF_OtBuf;

static inline void ot_buf_free(XF_OtBuf *b) {
    if (!b->on_stack && b->items) {
        xf_face_free(b->face, b->items);
        b->items = NULL;
    }
}

static uint16_t classify_glyph(const XF_SfntFace *f, uint32_t gid, uint32_t cp) {
    uint16_t gc = gdef_glyph_class(f, gid);
    if (gc != 0u) return gc;
    if (cp && xf_unicode_is_mark(cp)) return 3u;
    return 1u;
}

static bool ot_buf_reserve(XF_OtBuf *b, size_t need) {
    if (need <= b->cap) return true;
    if (need > OT_MAX_BUFFER) { b->oom = true; return false; }
    size_t next = b->cap ? b->cap * 2u : 32u;
    while (next < need) next *= 2u;
    if (next > OT_MAX_BUFFER) next = OT_MAX_BUFFER;
    XF_OtGlyph *grown;
    if (b->on_stack) {
        grown = xf_face_alloc(b->face, next * sizeof(XF_OtGlyph));
        if (!grown) { b->oom = true; return false; }
        if (b->len > 0u) memcpy(grown, b->items, b->len * sizeof(XF_OtGlyph));
        b->on_stack = false;
    } else {
        grown = xf_face_realloc(b->face, b->items,
                                b->cap * sizeof(XF_OtGlyph),
                                next * sizeof(XF_OtGlyph));
        if (!grown) { b->oom = true; return false; }
    }
    b->items = grown;
    b->cap = next;
    return true;
}

static bool ot_skip_glyph(const XF_SfntFace *f, const XF_OtGlyph *g,
                          uint16_t lflag, uint16_t mark_filter_set, uint32_t req_mask) {
    if (req_mask && (g->mask & req_mask) == 0u) return true;
    uint16_t gc = g->gclass;
    if ((lflag & OT_LOOKUP_IGNORE_BASE) && gc == 1u) return true;
    if ((lflag & OT_LOOKUP_IGNORE_LIGATURE) && gc == 2u) return true;
    if ((lflag & OT_LOOKUP_IGNORE_MARKS) && gc == 3u) return true;
    if (gc == 3u) {
        uint16_t mat = (uint16_t)(lflag >> 8);
        if (mat != 0u && gdef_mark_attach_class(f, g->gid) != mat) return true;
        if ((lflag & OT_LOOKUP_MARK_FILTER_SET) && !gdef_in_mark_set(f, mark_filter_set, g->gid)) {
            return true;
        }
    }
    return false;
}

static int ot_next_idx(const XF_SfntFace *f, const XF_OtBuf *b, int from,
                       uint16_t lflag, uint16_t mset, uint32_t rmask) {
    for (int i = from + 1; i < (int)b->len; ++i) {
        if (!ot_skip_glyph(f, &b->items[i], lflag, mset, rmask)) return i;
    }
    return -1;
}

static int ot_prev_idx(const XF_SfntFace *f, const XF_OtBuf *b, int from,
                       uint16_t lflag, uint16_t mset, uint32_t rmask) {
    for (int i = from - 1; i >= 0; --i) {
        if (!ot_skip_glyph(f, &b->items[i], lflag, mset, rmask)) return i;
    }
    return -1;
}

/* --- Lookup Collection from ScriptList / FeatureList --- */
typedef struct {
    uint32_t tag;
    uint32_t mask;
    uint32_t param;
} XF_FeatReq;

typedef struct {
    uint64_t m0, m1, m2;
} XF_GlyphDigest;

typedef struct {
    uint16_t lookup_idx;
    uint32_t mask;
    uint32_t param;
    XF_GlyphDigest digest;
} XF_PlannedLookup;

enum {
    OT_STAGE_STD_LIGA = 1,
    OT_STAGE_STD_NOLIGA,
    OT_STAGE_ARAB_1,
    OT_STAGE_ARAB_2,
    OT_STAGE_ARAB_3_LIGA,
    OT_STAGE_ARAB_3_NOLIGA,
    OT_STAGE_DEVA_1,
    OT_STAGE_DEVA_REPH,
    OT_STAGE_DEVA_2,
    OT_STAGE_DEVA_3,
    OT_STAGE_GPOS_KERN,
    OT_STAGE_GPOS_NOKERN,
    OT_PLAN_CACHE_SLOTS = 8
};

typedef struct {
    bool valid;
    bool is_gpos;
    bool has_kern;
    uint8_t stage_id;
    uint32_t script_tag;
    uint32_t lang_tag;
    uint32_t lru;
    uint16_t count;
    XF_PlannedLookup *lookups;
} XF_OtPlanSlot;

struct XF_OtCache {
    uint32_t tick;
    XF_OtPlanSlot slots[OT_PLAN_CACHE_SLOTS];
};

void xf_ot_cache_free(XF_SfntFace *f) {
    if (!f || !f->ot_cache) return;
    for (int i = 0; i < OT_PLAN_CACHE_SLOTS; ++i) {
        xf_face_free(f, f->ot_cache->slots[i].lookups);
    }
    xf_face_free(f, f->ot_cache);
    f->ot_cache = NULL;
}

static inline void digest_add_gid(XF_GlyphDigest *d, uint32_t gid) {
    d->m0 |= UINT64_C(1) << (gid & 63u);
    d->m1 |= UINT64_C(1) << ((gid >> 6) & 63u);
    d->m2 |= UINT64_C(1) << ((gid >> 10) & 63u);
}

static void digest_add_shift_range(uint64_t *m, uint32_t s, uint32_t e, unsigned shift) {
    uint32_t a = s >> shift, b = e >> shift;
    if (b - a >= 64u) { *m = ~UINT64_C(0); return; }
    for (uint32_t v = a; v <= b; ++v) *m |= UINT64_C(1) << (v & 63u);
}

static inline void digest_add_range(XF_GlyphDigest *d, uint32_t s, uint32_t e) {
    if (e < s) return;
    digest_add_shift_range(&d->m0, s, e, 0u);
    digest_add_shift_range(&d->m1, s, e, 6u);
    digest_add_shift_range(&d->m2, s, e, 10u);
}

static bool digest_add_coverage(XF_GlyphDigest *d, const uint8_t *tbl, uint32_t tbl_len,
                                uint32_t cov_off) {
    if (cov_off + 4u > tbl_len) return false;
    const uint8_t *p = tbl + cov_off;
    uint32_t rem = tbl_len - cov_off;
    uint16_t fmt = read16(p);
    if (fmt == 1u) {
        uint16_t cnt = read16(p + 2);
        if (4u + (uint32_t)cnt * 2u > rem) return false;
        for (uint16_t i = 0; i < cnt; ++i) {
            digest_add_gid(d, read16(p + 4u + (size_t)i * 2u));
        }
        return true;
    }
    if (fmt == 2u) {
        uint16_t rcnt = read16(p + 2);
        if (4u + (uint32_t)rcnt * 6u > rem) return false;
        for (uint16_t i = 0; i < rcnt; ++i) {
            const uint8_t *r = p + 4u + (size_t)i * 6u;
            digest_add_range(d, read16(r), read16(r + 2));
        }
        return true;
    }
    return false;
}

static XF_GlyphDigest digest_for_lookup(const uint8_t *tbl, uint32_t tbl_len,
                                        uint16_t lookup_idx, bool is_gpos) {
    XF_GlyphDigest all = { ~UINT64_C(0), ~UINT64_C(0), ~UINT64_C(0) };
    XF_GlyphDigest d = { 0u, 0u, 0u };
    if (!tbl || tbl_len < 10u) return all;
    uint16_t l_list_off = read16(tbl + 8);
    uint16_t total_l = read16(tbl + l_list_off);
    if (lookup_idx >= total_l || (uint32_t)l_list_off + 2u + (uint32_t)total_l * 2u > tbl_len) {
        return d;
    }
    uint32_t loff = (uint32_t)l_list_off + read16(tbl + l_list_off + 2u + (size_t)lookup_idx * 2u);
    if (loff + 6u > tbl_len) return d;
    uint16_t ltype = read16(tbl + loff);
    uint16_t scnt  = read16(tbl + loff + 4u);
    if (loff + 6u + (uint32_t)scnt * 2u > tbl_len) return all;

    for (uint16_t s = 0; s < scnt; ++s) {
        uint32_t sub_off = loff + read16(tbl + loff + 6u + (size_t)s * 2u);
        uint16_t etype = ltype;
        if ((!is_gpos && etype == 7u) || (is_gpos && etype == 9u)) {
            if (sub_off + 8u > tbl_len || read16(tbl + sub_off) != 1u) return all;
            etype = read16(tbl + sub_off + 2u);
            sub_off += read32(tbl + sub_off + 4u);
        }
        if (sub_off + 6u > tbl_len) return all;
        const uint8_t *p = tbl + sub_off;
        uint32_t rem = tbl_len - sub_off;
        uint16_t fmt = read16(p);
        uint32_t cov_off = 0u;
        bool ok = false;
        if ((!is_gpos && (etype == 1u || etype == 2u || etype == 3u || etype == 4u || etype == 8u)) ||
            (is_gpos && (etype >= 1u && etype <= 6u))) {
            cov_off = sub_off + read16(p + 2u);
            ok = true;
        } else if ((!is_gpos && etype == 5u) || (is_gpos && etype == 7u)) {
            if (fmt == 1u || fmt == 2u) {
                cov_off = sub_off + read16(p + 2u);
                ok = true;
            } else if (fmt == 3u && rem >= 8u && read16(p + 2u) >= 1u) {
                cov_off = sub_off + read16(p + 6u);
                ok = true;
            }
        } else if ((!is_gpos && etype == 6u) || (is_gpos && etype == 8u)) {
            if (fmt == 1u || fmt == 2u) {
                cov_off = sub_off + read16(p + 2u);
                ok = true;
            } else if (fmt == 3u) {
                uint16_t bcnt = read16(p + 2u);
                uint32_t ipos = 4u + (uint32_t)bcnt * 2u;
                if (ipos + 4u <= rem && read16(p + ipos) >= 1u) {
                    cov_off = sub_off + read16(p + ipos + 2u);
                    ok = true;
                }
            }
        }
        if (!ok || !digest_add_coverage(&d, tbl, tbl_len, cov_off)) return all;
    }
    return d;
}

static inline XF_GlyphDigest digest_for_buffer(const XF_OtBuf *b) {
    XF_GlyphDigest d = { 0u, 0u, 0u };
    for (size_t i = 0; i < b->len; ++i) {
        digest_add_gid(&d, b->items[i].gid);
    }
    return d;
}

static inline bool digest_may_have(XF_GlyphDigest buf_d, XF_GlyphDigest lk_d) {
    return ((buf_d.m0 & lk_d.m0) != 0u) &&
           ((buf_d.m1 & lk_d.m1) != 0u) &&
           ((buf_d.m2 & lk_d.m2) != 0u);
}

static uint32_t norm_script_tag(uint32_t tag) {
    uint8_t c0 = (uint8_t)(tag >> 24), c1 = (uint8_t)((tag >> 16) & 0xFFu);
    uint8_t c2 = (uint8_t)((tag >> 8) & 0xFFu), c3 = (uint8_t)(tag & 0xFFu);
    if (tag == XF_TAG('D','F','L','T') || tag == XF_TAG('Z','y','y','y') ||
        tag == XF_TAG('Z','i','n','h') || tag == XF_TAG('Z','z','z','z')) {
        return XF_TAG('D','F','L','T');
    }
    if (c0 >= 'A' && c0 <= 'Z') c0 = (uint8_t)(c0 - 'A' + 'a');
    if (c1 >= 'A' && c1 <= 'Z') c1 = (uint8_t)(c1 - 'A' + 'a');
    if (c2 >= 'A' && c2 <= 'Z') c2 = (uint8_t)(c2 - 'A' + 'a');
    if (c3 >= 'A' && c3 <= 'Z') c3 = (uint8_t)(c3 - 'A' + 'a');
    return XF_TAG(c0, c1, c2, c3);
}

static uint32_t indic_v2_tag(uint32_t lower_tag) {
    if (lower_tag == XF_TAG('d','e','v','a')) return XF_TAG('d','e','v','2');
    if (lower_tag == XF_TAG('b','e','n','g')) return XF_TAG('b','n','g','2');
    if (lower_tag == XF_TAG('g','u','r','u')) return XF_TAG('g','u','r','2');
    if (lower_tag == XF_TAG('g','u','j','r')) return XF_TAG('g','j','r','2');
    if (lower_tag == XF_TAG('o','r','y','a')) return XF_TAG('o','r','y','2');
    if (lower_tag == XF_TAG('t','a','m','l')) return XF_TAG('t','m','l','2');
    if (lower_tag == XF_TAG('t','e','l','u')) return XF_TAG('t','e','l','2');
    if (lower_tag == XF_TAG('k','n','d','a')) return XF_TAG('k','n','d','2');
    if (lower_tag == XF_TAG('m','l','y','m')) return XF_TAG('m','l','m','2');
    return 0u;
}

static uint32_t lang_to_ot_tag(const char *lang) {
    if (!lang || !lang[0] || (lang[0] == 'u' && lang[1] == 'n' && lang[2] == 'd')) return 0u;
    /* Minimal BCP-47 primary subtag -> OpenType 4-char uppercase tag for common locl distinctions. */
    char p[4] = {0, 0, 0, 0};
    int n = 0;
    for (int i = 0; lang[i] && lang[i] != '-' && lang[i] != '_' && n < 3; ++i) {
        char c = lang[i];
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        p[n++] = c;
    }
    if (n == 2) {
        if (p[0] == 'T' && p[1] == 'R') return XF_TAG('T','R','K',' ');
        if (p[0] == 'A' && p[1] == 'Z') return XF_TAG('A','Z','E',' ');
        if (p[0] == 'R' && p[1] == 'O') return XF_TAG('R','O','M',' ');
        if (p[0] == 'P' && p[1] == 'L') return XF_TAG('P','L','K',' ');
        if (p[0] == 'S' && p[1] == 'R') return XF_TAG('S','R','B',' ');
        if (p[0] == 'B' && p[1] == 'G') return XF_TAG('B','G','R',' ');
        if (p[0] == 'U' && p[1] == 'R') return XF_TAG('U','R','D',' ');
        if (p[0] == 'F' && p[1] == 'A') return XF_TAG('F','A','R',' ');
        if (p[0] == 'A' && p[1] == 'R') return XF_TAG('A','R','A',' ');
        if (p[0] == 'J' && p[1] == 'A') return XF_TAG('J','A','N',' ');
        if (p[0] == 'K' && p[1] == 'O') return XF_TAG('K','O','R',' ');
        if (p[0] == 'Z' && p[1] == 'H') return XF_TAG('Z','H','S',' ');
    }
    return 0u;
}

static size_t collect_lookups(const uint8_t *tbl, uint32_t tbl_len,
                              uint32_t script_tag, uint32_t lang_tag,
                              const XF_FeatReq *reqs, size_t req_cnt,
                              XF_PlannedLookup *out_plan, size_t max_plan,
                              bool *out_has_kern) {
    if (out_has_kern) *out_has_kern = false;
    if (!tbl || tbl_len < 10u || !req_cnt) return 0u;
    if (read16(tbl) != 1u) return 0u;
    uint16_t s_list_off = read16(tbl + 4);
    uint16_t f_list_off = read16(tbl + 6);
    uint16_t l_list_off = read16(tbl + 8);
    if (s_list_off + 2u > tbl_len || f_list_off + 2u > tbl_len || l_list_off + 2u > tbl_len) {
        return 0u;
    }

    uint32_t cands[3];
    size_t n_cands = 0;
    uint32_t s_low = norm_script_tag(script_tag);
    uint32_t s_v2  = indic_v2_tag(s_low);
    if (s_v2) cands[n_cands++] = s_v2;
    if (s_low != XF_TAG('D','F','L','T')) cands[n_cands++] = s_low;
    cands[n_cands++] = XF_TAG('D','F','L','T');

    uint16_t scnt = read16(tbl + s_list_off);
    if ((uint32_t)s_list_off + 2u + (uint32_t)scnt * 6u > tbl_len) return 0u;

    uint32_t script_off = 0u;
    for (size_t c = 0; c < n_cands && !script_off; ++c) {
        for (uint16_t i = 0; i < scnt; ++i) {
            uint32_t stg = read32(tbl + s_list_off + 2u + (size_t)i * 6u);
            if (stg == cands[c]) {
                script_off = (uint32_t)s_list_off + read16(tbl + s_list_off + 6u + (size_t)i * 6u);
                break;
            }
        }
    }
    if (!script_off || script_off + 4u > tbl_len) return 0u;

    uint16_t def_ls_rel = read16(tbl + script_off);
    uint16_t ls_cnt     = read16(tbl + script_off + 2u);
    uint32_t ls_off = 0u;
    if (lang_tag && script_off + 4u + (uint32_t)ls_cnt * 6u <= tbl_len) {
        for (uint16_t i = 0; i < ls_cnt; ++i) {
            if (read32(tbl + script_off + 4u + (size_t)i * 6u) == lang_tag) {
                ls_off = script_off + read16(tbl + script_off + 8u + (size_t)i * 6u);
                break;
            }
        }
    }
    if (!ls_off && def_ls_rel) ls_off = script_off + def_ls_rel;
    if (!ls_off || ls_off + 6u > tbl_len) return 0u;

    uint16_t req_fidx = read16(tbl + ls_off + 2u);
    uint16_t f_idx_cnt = read16(tbl + ls_off + 4u);
    if (ls_off + 6u + (uint32_t)f_idx_cnt * 2u > tbl_len) return 0u;

    uint16_t total_feats   = read16(tbl + f_list_off);
    uint16_t total_lookups = read16(tbl + l_list_off);
    if ((uint32_t)f_list_off + 2u + (uint32_t)total_feats * 6u > tbl_len) return 0u;

    size_t plan_cnt = 0u;

    for (uint32_t fi_pos = 0; fi_pos <= f_idx_cnt; ++fi_pos) {
        uint16_t fidx = (fi_pos == 0u) ? req_fidx : read16(tbl + ls_off + 6u + (size_t)(fi_pos - 1u) * 2u);
        if (fidx == 0xFFFFu || fidx >= total_feats) continue;
        uint32_t ftag = read32(tbl + f_list_off + 2u + (size_t)fidx * 6u);
        uint32_t foff = (uint32_t)f_list_off + read16(tbl + f_list_off + 6u + (size_t)fidx * 6u);
        if (foff + 4u > tbl_len) continue;

        uint32_t matched_mask = 0u;
        uint32_t matched_param = 0u;
        bool matched = (fi_pos == 0u);
        if (matched) matched_mask = 0xFFFFFFFFu;
        for (size_t r = 0; r < req_cnt; ++r) {
            if (reqs[r].tag == ftag) {
                matched = true;
                matched_mask |= reqs[r].mask;
                matched_param = reqs[r].param;
            }
        }
        if (!matched || !matched_mask) continue;

        uint16_t lcnt = read16(tbl + foff + 2u);
        if (foff + 4u + (uint32_t)lcnt * 2u > tbl_len) continue;
        if (out_has_kern && ftag == XF_TAG('k','e','r','n') && lcnt > 0u) *out_has_kern = true;
        for (uint16_t k = 0; k < lcnt; ++k) {
            uint16_t lidx = read16(tbl + foff + 4u + (size_t)k * 2u);
            if (lidx >= total_lookups) continue;
            bool exists = false;
            for (size_t p = 0; p < plan_cnt; ++p) {
                if (out_plan[p].lookup_idx == lidx) {
                    out_plan[p].mask |= matched_mask;
                    exists = true;
                    break;
                }
            }
            if (!exists && plan_cnt < max_plan) {
                /* Insert sorted by lookup_idx (OpenType LookupList execution order). */
                size_t ins = plan_cnt;
                while (ins > 0u && out_plan[ins - 1u].lookup_idx > lidx) {
                    out_plan[ins] = out_plan[ins - 1u];
                    --ins;
                }
                out_plan[ins] = (XF_PlannedLookup){
                    .lookup_idx = lidx, .mask = matched_mask, .param = matched_param,
                    .digest = { ~UINT64_C(0), ~UINT64_C(0), ~UINT64_C(0) }
                };
                ++plan_cnt;
            }
        }
    }
    return plan_cnt;
}

static XF_OtPlanSlot *ot_get_cached_plan(XF_SfntFace *f, bool is_gpos, uint8_t stage_id,
                                         uint32_t script_tag, uint32_t lang_tag,
                                         const XF_FeatReq *reqs, size_t req_cnt,
                                         bool *out_oom) {
    *out_oom = false;
    if (!f->ot_cache) {
        f->ot_cache = xf_face_alloc(f, sizeof(XF_OtCache));
        if (!f->ot_cache) { *out_oom = true; return NULL; }
        memset(f->ot_cache, 0, sizeof(XF_OtCache));
    }
    XF_OtCache *cache = f->ot_cache;
    uint32_t tick = ++cache->tick;

    int victim = 0;
    uint32_t oldest = UINT32_MAX;
    for (int i = 0; i < OT_PLAN_CACHE_SLOTS; ++i) {
        XF_OtPlanSlot *s = &cache->slots[i];
        if (s->valid && s->is_gpos == is_gpos && s->stage_id == stage_id &&
            s->script_tag == script_tag && s->lang_tag == lang_tag) {
            s->lru = tick;
            return s;
        }
        if (!s->valid) {
            victim = i;
            oldest = 0u;
        } else if (s->lru < oldest) {
            oldest = s->lru;
            victim = i;
        }
    }

    const uint8_t *tbl = is_gpos ? f->gpos_data : f->gsub_data;
    uint32_t tbl_len = is_gpos ? f->gpos_len : f->gsub_len;
    XF_PlannedLookup tmp[128];
    bool has_kern = false;
    size_t n = collect_lookups(tbl, tbl_len, script_tag, lang_tag, reqs, req_cnt, tmp, 128u, &has_kern);
    for (size_t i = 0; i < n; ++i) {
        tmp[i].digest = digest_for_lookup(tbl, tbl_len, tmp[i].lookup_idx, is_gpos);
    }

    XF_PlannedLookup *copy = NULL;
    if (n > 0u) {
        copy = xf_face_alloc(f, n * sizeof(XF_PlannedLookup));
        if (!copy) { *out_oom = true; return NULL; }
        memcpy(copy, tmp, n * sizeof(XF_PlannedLookup));
    }

    XF_OtPlanSlot *slot = &cache->slots[victim];
    xf_face_free(f, slot->lookups);
    *slot = (XF_OtPlanSlot){
        .valid = true,
        .is_gpos = is_gpos,
        .has_kern = has_kern,
        .stage_id = stage_id,
        .script_tag = script_tag,
        .lang_tag = lang_tag,
        .lru = tick,
        .count = (uint16_t)n,
        .lookups = copy
    };
    return slot;
}

/* --- Context & Chaining Context Matcher (Shared by GSUB 5/6 and GPOS 7/8) --- */
static bool match_context_subtable(const XF_SfntFace *f, const uint8_t *tbl, uint32_t tbl_len,
                                   uint32_t sub_off, bool is_chain,
                                   uint16_t lflag, uint16_t mset, uint32_t rmask,
                                   const XF_OtBuf *b, int cur_idx,
                                   int *out_match_indices, int *out_input_cnt,
                                   uint32_t *out_rec_off, uint16_t *out_rec_cnt) {
    if (sub_off + 6u > tbl_len) return false;
    const uint8_t *p = tbl + sub_off;
    uint32_t rem = tbl_len - sub_off;
    uint16_t fmt = read16(p);

    if (!is_chain) {
        if (fmt == 1u) {
            uint16_t cov_rel = read16(p + 2), rset_cnt = read16(p + 4);
            int cidx = ot_coverage(tbl, tbl_len, sub_off + cov_rel, b->items[cur_idx].gid);
            if (cidx < 0 || (uint32_t)cidx >= rset_cnt || 6u + (uint32_t)rset_cnt * 2u > rem) return false;
            uint16_t rs_rel = read16(p + 6u + (size_t)cidx * 2u);
            if (!rs_rel || (uint32_t)rs_rel + 2u > rem) return false;
            uint16_t rcnt = read16(p + rs_rel);
            if ((uint32_t)rs_rel + 2u + (uint32_t)rcnt * 2u > rem) return false;
            for (uint16_t r = 0; r < rcnt; ++r) {
                uint32_t roff = (uint32_t)rs_rel + read16(p + rs_rel + 2u + (size_t)r * 2u);
                if (roff + 4u > rem) continue;
                uint16_t gcnt = read16(p + roff), scnt = read16(p + roff + 2u);
                if (gcnt < 1u || gcnt > 32u || roff + 4u + (uint32_t)(gcnt - 1u) * 2u + (uint32_t)scnt * 4u > rem) continue;
                out_match_indices[0] = cur_idx;
                int at = cur_idx;
                bool ok = true;
                for (uint16_t k = 1; k < gcnt; ++k) {
                    at = ot_next_idx(f, b, at, lflag, mset, rmask);
                    if (at < 0 || b->items[at].gid != read16(p + roff + 4u + (size_t)(k - 1u) * 2u)) {
                        ok = false; break;
                    }
                    out_match_indices[k] = at;
                }
                if (ok) {
                    *out_input_cnt = gcnt;
                    *out_rec_off = sub_off + roff + 4u + (uint32_t)(gcnt - 1u) * 2u;
                    *out_rec_cnt = scnt;
                    return true;
                }
            }
            return false;
        }
        if (fmt == 2u) {
            if (rem < 8u) return false;
            uint16_t cov_rel = read16(p + 2), cd_rel = read16(p + 4), cset_cnt = read16(p + 6);
            if (ot_coverage(tbl, tbl_len, sub_off + cov_rel, b->items[cur_idx].gid) < 0) return false;
            uint16_t cls0 = ot_classdef(tbl, tbl_len, sub_off + cd_rel, b->items[cur_idx].gid);
            if (cls0 >= cset_cnt || 8u + (uint32_t)cset_cnt * 2u > rem) return false;
            uint16_t cs_rel = read16(p + 8u + (size_t)cls0 * 2u);
            if (!cs_rel || (uint32_t)cs_rel + 2u > rem) return false;
            uint16_t rcnt = read16(p + cs_rel);
            if ((uint32_t)cs_rel + 2u + (uint32_t)rcnt * 2u > rem) return false;
            for (uint16_t r = 0; r < rcnt; ++r) {
                uint32_t roff = (uint32_t)cs_rel + read16(p + cs_rel + 2u + (size_t)r * 2u);
                if (roff + 4u > rem) continue;
                uint16_t gcnt = read16(p + roff), scnt = read16(p + roff + 2u);
                if (gcnt < 1u || gcnt > 32u || roff + 4u + (uint32_t)(gcnt - 1u) * 2u + (uint32_t)scnt * 4u > rem) continue;
                out_match_indices[0] = cur_idx;
                int at = cur_idx;
                bool ok = true;
                for (uint16_t k = 1; k < gcnt; ++k) {
                    at = ot_next_idx(f, b, at, lflag, mset, rmask);
                    if (at < 0 || ot_classdef(tbl, tbl_len, sub_off + cd_rel, b->items[at].gid) !=
                                  read16(p + roff + 4u + (size_t)(k - 1u) * 2u)) {
                        ok = false; break;
                    }
                    out_match_indices[k] = at;
                }
                if (ok) {
                    *out_input_cnt = gcnt;
                    *out_rec_off = sub_off + roff + 4u + (uint32_t)(gcnt - 1u) * 2u;
                    *out_rec_cnt = scnt;
                    return true;
                }
            }
            return false;
        }
        if (fmt == 3u) {
            uint16_t gcnt = read16(p + 2), scnt = read16(p + 4);
            if (gcnt < 1u || gcnt > 32u || 6u + (uint32_t)gcnt * 2u + (uint32_t)scnt * 4u > rem) return false;
            int at = cur_idx;
            for (uint16_t k = 0; k < gcnt; ++k) {
                if (k > 0u) at = ot_next_idx(f, b, at, lflag, mset, rmask);
                if (at < 0) return false;
                uint16_t cov_rel = read16(p + 6u + (size_t)k * 2u);
                if (ot_coverage(tbl, tbl_len, sub_off + cov_rel, b->items[at].gid) < 0) return false;
                out_match_indices[k] = at;
            }
            *out_input_cnt = gcnt;
            *out_rec_off = sub_off + 6u + (uint32_t)gcnt * 2u;
            *out_rec_cnt = scnt;
            return true;
        }
        return false;
    }

    /* Chaining Context (GSUB 6 / GPOS 8). */
    if (fmt == 1u) {
        uint16_t cov_rel = read16(p + 2), rset_cnt = read16(p + 4);
        int cidx = ot_coverage(tbl, tbl_len, sub_off + cov_rel, b->items[cur_idx].gid);
        if (cidx < 0 || (uint32_t)cidx >= rset_cnt || 6u + (uint32_t)rset_cnt * 2u > rem) return false;
        uint16_t rs_rel = read16(p + 6u + (size_t)cidx * 2u);
        if (!rs_rel || (uint32_t)rs_rel + 2u > rem) return false;
        uint16_t rcnt = read16(p + rs_rel);
        if ((uint32_t)rs_rel + 2u + (uint32_t)rcnt * 2u > rem) return false;
        for (uint16_t r = 0; r < rcnt; ++r) {
            uint32_t pos = (uint32_t)rs_rel + read16(p + rs_rel + 2u + (size_t)r * 2u);
            if (pos + 2u > rem) continue;
            uint16_t bcnt = read16(p + pos); pos += 2u;
            if (pos + (uint32_t)bcnt * 2u + 2u > rem) continue;
            const uint8_t *barr = p + pos; pos += (uint32_t)bcnt * 2u;
            uint16_t icnt = read16(p + pos); pos += 2u;
            if (icnt < 1u || icnt > 32u || pos + (uint32_t)(icnt - 1u) * 2u + 2u > rem) continue;
            const uint8_t *iarr = p + pos; pos += (uint32_t)(icnt - 1u) * 2u;
            uint16_t lcnt = read16(p + pos); pos += 2u;
            if (pos + (uint32_t)lcnt * 2u + 2u > rem) continue;
            const uint8_t *larr = p + pos; pos += (uint32_t)lcnt * 2u;
            uint16_t scnt = read16(p + pos); pos += 2u;
            if (pos + (uint32_t)scnt * 4u > rem) continue;

            int back = cur_idx;
            bool ok = true;
            for (uint16_t k = 0; k < bcnt; ++k) {
                back = ot_prev_idx(f, b, back, lflag, mset, 0u);
                if (back < 0 || b->items[back].gid != read16(barr + (size_t)k * 2u)) { ok = false; break; }
            }
            if (!ok) continue;
            out_match_indices[0] = cur_idx;
            int at = cur_idx;
            for (uint16_t k = 1; k < icnt; ++k) {
                at = ot_next_idx(f, b, at, lflag, mset, rmask);
                if (at < 0 || b->items[at].gid != read16(iarr + (size_t)(k - 1u) * 2u)) { ok = false; break; }
                out_match_indices[k] = at;
            }
            if (!ok) continue;
            for (uint16_t k = 0; k < lcnt; ++k) {
                at = ot_next_idx(f, b, at, lflag, mset, 0u);
                if (at < 0 || b->items[at].gid != read16(larr + (size_t)k * 2u)) { ok = false; break; }
            }
            if (ok) {
                *out_input_cnt = icnt;
                *out_rec_off = sub_off + pos;
                *out_rec_cnt = scnt;
                return true;
            }
        }
        return false;
    }
    if (fmt == 2u) {
        if (rem < 12u) return false;
        uint16_t cov_rel = read16(p + 2);
        uint16_t bcd_rel = read16(p + 4), icd_rel = read16(p + 6), lcd_rel = read16(p + 8);
        uint16_t cset_cnt = read16(p + 10);
        if (ot_coverage(tbl, tbl_len, sub_off + cov_rel, b->items[cur_idx].gid) < 0) return false;
        uint16_t cls0 = ot_classdef(tbl, tbl_len, sub_off + icd_rel, b->items[cur_idx].gid);
        if (cls0 >= cset_cnt || 12u + (uint32_t)cset_cnt * 2u > rem) return false;
        uint16_t cs_rel = read16(p + 12u + (size_t)cls0 * 2u);
        if (!cs_rel || (uint32_t)cs_rel + 2u > rem) return false;
        uint16_t rcnt = read16(p + cs_rel);
        if ((uint32_t)cs_rel + 2u + (uint32_t)rcnt * 2u > rem) return false;
        for (uint16_t r = 0; r < rcnt; ++r) {
            uint32_t pos = (uint32_t)cs_rel + read16(p + cs_rel + 2u + (size_t)r * 2u);
            if (pos + 2u > rem) continue;
            uint16_t bcnt = read16(p + pos); pos += 2u;
            if (pos + (uint32_t)bcnt * 2u + 2u > rem) continue;
            const uint8_t *barr = p + pos; pos += (uint32_t)bcnt * 2u;
            uint16_t icnt = read16(p + pos); pos += 2u;
            if (icnt < 1u || icnt > 32u || pos + (uint32_t)(icnt - 1u) * 2u + 2u > rem) continue;
            const uint8_t *iarr = p + pos; pos += (uint32_t)(icnt - 1u) * 2u;
            uint16_t lcnt = read16(p + pos); pos += 2u;
            if (pos + (uint32_t)lcnt * 2u + 2u > rem) continue;
            const uint8_t *larr = p + pos; pos += (uint32_t)lcnt * 2u;
            uint16_t scnt = read16(p + pos); pos += 2u;
            if (pos + (uint32_t)scnt * 4u > rem) continue;

            int back = cur_idx;
            bool ok = true;
            for (uint16_t k = 0; k < bcnt; ++k) {
                back = ot_prev_idx(f, b, back, lflag, mset, 0u);
                if (back < 0 || ot_classdef(tbl, tbl_len, sub_off + bcd_rel, b->items[back].gid) !=
                                read16(barr + (size_t)k * 2u)) {
                    ok = false; break;
                }
            }
            if (!ok) continue;
            out_match_indices[0] = cur_idx;
            int at = cur_idx;
            for (uint16_t k = 1; k < icnt; ++k) {
                at = ot_next_idx(f, b, at, lflag, mset, rmask);
                if (at < 0 || ot_classdef(tbl, tbl_len, sub_off + icd_rel, b->items[at].gid) !=
                              read16(iarr + (size_t)(k - 1u) * 2u)) {
                    ok = false; break;
                }
                out_match_indices[k] = at;
            }
            if (!ok) continue;
            for (uint16_t k = 0; k < lcnt; ++k) {
                at = ot_next_idx(f, b, at, lflag, mset, 0u);
                if (at < 0 || ot_classdef(tbl, tbl_len, sub_off + lcd_rel, b->items[at].gid) !=
                              read16(larr + (size_t)k * 2u)) {
                    ok = false; break;
                }
            }
            if (ok) {
                *out_input_cnt = icnt;
                *out_rec_off = sub_off + pos;
                *out_rec_cnt = scnt;
                return true;
            }
        }
        return false;
    }
    if (fmt == 3u) {
        uint32_t pos = 2u;
        if (pos + 2u > rem) return false;
        uint16_t bcnt = read16(p + pos); pos += 2u;
        if (pos + (uint32_t)bcnt * 2u + 2u > rem) return false;
        const uint8_t *barr = p + pos; pos += (uint32_t)bcnt * 2u;
        uint16_t icnt = read16(p + pos); pos += 2u;
        if (icnt < 1u || icnt > 32u || pos + (uint32_t)icnt * 2u + 2u > rem) return false;
        const uint8_t *iarr = p + pos; pos += (uint32_t)icnt * 2u;
        uint16_t lcnt = read16(p + pos); pos += 2u;
        if (pos + (uint32_t)lcnt * 2u + 2u > rem) return false;
        const uint8_t *larr = p + pos; pos += (uint32_t)lcnt * 2u;
        uint16_t scnt = read16(p + pos); pos += 2u;
        if (pos + (uint32_t)scnt * 4u > rem) return false;

        int at = cur_idx;
        for (uint16_t k = 0; k < icnt; ++k) {
            if (k > 0u) at = ot_next_idx(f, b, at, lflag, mset, rmask);
            if (at < 0) return false;
            if (ot_coverage(tbl, tbl_len, sub_off + read16(iarr + (size_t)k * 2u), b->items[at].gid) < 0) {
                return false;
            }
            out_match_indices[k] = at;
        }
        int back = cur_idx;
        for (uint16_t k = 0; k < bcnt; ++k) {
            back = ot_prev_idx(f, b, back, lflag, mset, 0u);
            if (back < 0) return false;
            if (ot_coverage(tbl, tbl_len, sub_off + read16(barr + (size_t)k * 2u), b->items[back].gid) < 0) {
                return false;
            }
        }
        for (uint16_t k = 0; k < lcnt; ++k) {
            at = ot_next_idx(f, b, at, lflag, mset, 0u);
            if (at < 0) return false;
            if (ot_coverage(tbl, tbl_len, sub_off + read16(larr + (size_t)k * 2u), b->items[at].gid) < 0) {
                return false;
            }
        }
        *out_input_cnt = icnt;
        *out_rec_off = sub_off + pos;
        *out_rec_cnt = scnt;
        return true;
    }
    return false;
}

/* --- GSUB Engine --- */
static bool gsub_apply_at(XF_OtBuf *b, uint16_t lookup_idx, int *inout_idx,
                          uint32_t req_mask, uint32_t param, int depth);

static bool gsub_subtable_at(XF_OtBuf *b, uint16_t ltype, uint16_t lflag, uint16_t mset,
                             uint32_t sub_off, int *inout_idx,
                             uint32_t req_mask, uint32_t param, int depth) {
    const XF_SfntFace *f = b->face;
    const uint8_t *tbl = f->gsub_data;
    uint32_t tbl_len = f->gsub_len;
    int idx = *inout_idx;
    if (idx < 0 || (size_t)idx >= b->len || sub_off + 4u > tbl_len) return false;

    if (ltype == 7u) {
        if (sub_off + 8u > tbl_len || read16(tbl + sub_off) != 1u) return false;
        uint16_t ext_type = read16(tbl + sub_off + 2u);
        uint32_t ext_rel  = read32(tbl + sub_off + 4u);
        if (ext_type == 7u || (uint64_t)sub_off + ext_rel >= tbl_len) return false;
        ltype = ext_type;
        sub_off += ext_rel;
    }

    const uint8_t *p = tbl + sub_off;
    uint32_t rem = tbl_len - sub_off;
    uint16_t fmt = read16(p);

    switch (ltype) {
        case 1u: { /* SingleSubst */
            if (rem < 6u) return false;
            int cidx = ot_coverage(tbl, tbl_len, sub_off + read16(p + 2), b->items[idx].gid);
            if (cidx < 0) return false;
            uint16_t new_gid = 0;
            if (fmt == 1u) {
                new_gid = (uint16_t)(b->items[idx].gid + read16(p + 4));
            } else if (fmt == 2u) {
                uint16_t gcnt = read16(p + 4);
                if ((uint32_t)cidx >= gcnt || 6u + (uint32_t)gcnt * 2u > rem) return false;
                new_gid = read16(p + 6u + (size_t)cidx * 2u);
            } else return false;
            if (new_gid >= f->info.num_glyphs) return false;
            b->items[idx].gid = new_gid;
            b->items[idx].gclass = classify_glyph(f, new_gid, 0u);
            b->items[idx].is_ignorable = false;
            *inout_idx = idx + 1;
            return true;
        }

        case 2u: { /* MultipleSubst */
            if (fmt != 1u || rem < 6u) return false;
            int cidx = ot_coverage(tbl, tbl_len, sub_off + read16(p + 2), b->items[idx].gid);
            uint16_t scnt = read16(p + 4);
            if (cidx < 0 || (uint32_t)cidx >= scnt || 6u + (uint32_t)scnt * 2u > rem) return false;
            uint32_t seq_off = (uint32_t)read16(p + 6u + (size_t)cidx * 2u);
            if (seq_off + 2u > rem) return false;
            uint16_t gcnt = read16(p + seq_off);
            if (seq_off + 2u + (uint32_t)gcnt * 2u > rem) return false;
            if (gcnt == 0u) {
                /* OpenType allows 0-length deletion in MultipleSubst. */
                if ((size_t)(idx + 1) < b->len) {
                    memmove(&b->items[idx], &b->items[idx + 1],
                            (b->len - (size_t)(idx + 1)) * sizeof(XF_OtGlyph));
                }
                --b->len;
                return true;
            }
            if (!ot_buf_reserve(b, b->len + (size_t)(gcnt - 1u))) return false;
            XF_OtGlyph orig = b->items[idx];
            if (gcnt > 1u && (size_t)(idx + 1) < b->len) {
                memmove(&b->items[idx + gcnt], &b->items[idx + 1],
                        (b->len - (size_t)(idx + 1)) * sizeof(XF_OtGlyph));
            }
            b->len += (size_t)(gcnt - 1u);
            for (uint16_t k = 0; k < gcnt; ++k) {
                uint16_t ng = read16(p + seq_off + 2u + (size_t)k * 2u);
                XF_OtGlyph item = orig;
                item.gid = ng < f->info.num_glyphs ? ng : 0u;
                item.gclass = classify_glyph(f, item.gid, 0u);
                item.is_ignorable = false;
                b->items[idx + k] = item;
            }
            *inout_idx = idx + (int)gcnt;
            return true;
        }

        case 3u: { /* AlternateSubst */
            if (fmt != 1u || rem < 6u) return false;
            int cidx = ot_coverage(tbl, tbl_len, sub_off + read16(p + 2), b->items[idx].gid);
            uint16_t acnt = read16(p + 4);
            if (cidx < 0 || (uint32_t)cidx >= acnt || 6u + (uint32_t)acnt * 2u > rem) return false;
            uint32_t aset_off = (uint32_t)read16(p + 6u + (size_t)cidx * 2u);
            if (aset_off + 2u > rem) return false;
            uint16_t gcnt = read16(p + aset_off);
            if (!gcnt || aset_off + 2u + (uint32_t)gcnt * 2u > rem) return false;
            uint32_t pick = (param > 0u && param <= gcnt) ? (param - 1u) : 0u;
            uint16_t ng = read16(p + aset_off + 2u + (size_t)pick * 2u);
            if (ng >= f->info.num_glyphs) return false;
            b->items[idx].gid = ng;
            b->items[idx].gclass = classify_glyph(f, ng, 0u);
            b->items[idx].is_ignorable = false;
            *inout_idx = idx + 1;
            return true;
        }

        case 4u: { /* LigatureSubst */
            if (fmt != 1u || rem < 6u) return false;
            int cidx = ot_coverage(tbl, tbl_len, sub_off + read16(p + 2), b->items[idx].gid);
            uint16_t lset_cnt = read16(p + 4);
            if (cidx < 0 || (uint32_t)cidx >= lset_cnt || 6u + (uint32_t)lset_cnt * 2u > rem) return false;
            uint32_t lset_off = (uint32_t)read16(p + 6u + (size_t)cidx * 2u);
            if (lset_off + 2u > rem) return false;
            uint16_t lig_cnt = read16(p + lset_off);
            if (lset_off + 2u + (uint32_t)lig_cnt * 2u > rem) return false;

            for (uint16_t li = 0; li < lig_cnt; ++li) {
                uint32_t loff = lset_off + read16(p + lset_off + 2u + (size_t)li * 2u);
                if (loff + 4u > rem) continue;
                uint16_t lig_gid = read16(p + loff);
                uint16_t comp_cnt = read16(p + loff + 2u);
                if (comp_cnt < 2u || comp_cnt > 32u ||
                    loff + 4u + (uint32_t)(comp_cnt - 1u) * 2u > rem ||
                    lig_gid >= f->info.num_glyphs) {
                    continue;
                }
                int matched_pos[32];
                matched_pos[0] = idx;
                int at = idx;
                bool ok = true;
                for (uint16_t c = 1; c < comp_cnt; ++c) {
                    at = ot_next_idx(f, b, at, lflag, mset, req_mask);
                    if (at < 0 || b->items[at].gid != read16(p + loff + 4u + (size_t)(c - 1u) * 2u)) {
                        ok = false;
                        break;
                    }
                    matched_pos[c] = at;
                }
                if (!ok) continue;

                /* Merge clusters across [idx .. last_pos], preserve skipped marks after ligature! */
                int last_pos = matched_pos[comp_cnt - 1u];
                uint32_t min_cluster = b->items[idx].cluster;
                uint32_t union_mask = 0u;
                for (int m = idx; m <= last_pos; ++m) {
                    if (b->items[m].cluster < min_cluster) min_cluster = b->items[m].cluster;
                    union_mask |= b->items[m].mask;
                }

                uint8_t lid = ++b->next_lig_id;
                if (lid == 0u) lid = ++b->next_lig_id;

                XF_OtGlyph lig = b->items[idx];
                lig.gid = lig_gid;
                lig.cluster = min_cluster;
                lig.mask = union_mask;
                lig.gclass = classify_glyph(f, lig_gid, 0u);
                if (lig.gclass == 1u) lig.gclass = 2u; /* Ligature */
                lig.lig_id = lid;
                lig.lig_comp = 0u;
                lig.is_ignorable = false;

                int write_pos = idx;
                b->items[write_pos++] = lig;
                uint8_t cur_comp = 0u;
                uint16_t next_match_slot = 1u;
                for (int m = idx + 1; m <= last_pos; ++m) {
                    if (next_match_slot < comp_cnt && m == matched_pos[next_match_slot]) {
                        cur_comp = (uint8_t)next_match_slot;
                        ++next_match_slot;
                    } else {
                        /* Skipped intervening mark: keep it with component index for MarkLigPos. */
                        XF_OtGlyph mk = b->items[m];
                        mk.cluster = min_cluster;
                        mk.lig_id = lid;
                        mk.lig_comp = cur_comp;
                        b->items[write_pos++] = mk;
                    }
                }
                int removed = (last_pos + 1) - write_pos;
                if (removed > 0 && (size_t)(last_pos + 1) < b->len) {
                    memmove(&b->items[write_pos], &b->items[last_pos + 1],
                            (b->len - (size_t)(last_pos + 1)) * sizeof(XF_OtGlyph));
                }
                b->len -= (size_t)removed;
                *inout_idx = write_pos;
                return true;
            }
            return false;
        }

        case 5u: /* ContextSubst */
        case 6u: { /* ChainContextSubst */
            if (depth >= OT_MAX_RECURSION) return false;
            int match_pos[32];
            int icnt = 0;
            uint32_t rec_off = 0;
            uint16_t rec_cnt = 0;
            if (!match_context_subtable(f, tbl, tbl_len, sub_off, ltype == 6u,
                                        lflag, mset, req_mask, b, idx,
                                        match_pos, &icnt, &rec_off, &rec_cnt)) {
                return false;
            }
            int end_pos = match_pos[icnt - 1] + 1;
            for (uint16_t r = 0; r < rec_cnt; ++r) {
                uint16_t seq_idx    = read16(tbl + rec_off + (size_t)r * 4u);
                uint16_t nested_idx = read16(tbl + rec_off + (size_t)r * 4u + 2u);
                if (seq_idx >= (uint16_t)icnt) continue;
                int target_pos = match_pos[seq_idx];
                size_t before_len = b->len;
                int dummy = target_pos;
                (void)gsub_apply_at(b, nested_idx, &dummy, 0u, 0u, depth + 1);
                if (b->oom) return false;
                int delta_len = (int)b->len - (int)before_len;
                if (delta_len != 0) {
                    end_pos += delta_len;
                    for (int k = (int)seq_idx + 1; k < icnt; ++k) {
                        match_pos[k] += delta_len;
                    }
                }
            }
            if (end_pos <= idx) end_pos = idx + 1;
            if ((size_t)end_pos > b->len) end_pos = (int)b->len;
            *inout_idx = end_pos;
            return true;
        }

        default:
            return false;
    }
}

static bool gsub_apply_at(XF_OtBuf *b, uint16_t lookup_idx, int *inout_idx,
                          uint32_t req_mask, uint32_t param, int depth) {
    const XF_SfntFace *f = b->face;
    const uint8_t *tbl = f->gsub_data;
    uint32_t tbl_len = f->gsub_len;
    uint16_t l_list_off = read16(tbl + 8);
    uint16_t total_l = read16(tbl + l_list_off);
    if (lookup_idx >= total_l || (uint32_t)l_list_off + 2u + (uint32_t)total_l * 2u > tbl_len) {
        return false;
    }
    uint32_t loff = (uint32_t)l_list_off + read16(tbl + l_list_off + 2u + (size_t)lookup_idx * 2u);
    if (loff + 6u > tbl_len) return false;
    uint16_t ltype = read16(tbl + loff);
    uint16_t lflag = read16(tbl + loff + 2u);
    uint16_t scnt  = read16(tbl + loff + 4u);
    uint32_t mset_pos = loff + 6u + (uint32_t)scnt * 2u;
    if (mset_pos + ((lflag & OT_LOOKUP_MARK_FILTER_SET) ? 2u : 0u) > tbl_len) return false;
    uint16_t mset = (lflag & OT_LOOKUP_MARK_FILTER_SET) ? read16(tbl + mset_pos) : 0u;

    if (*inout_idx < 0 || (size_t)(*inout_idx) >= b->len) return false;
    if (ot_skip_glyph(f, &b->items[*inout_idx], lflag, mset, req_mask)) return false;

    for (uint16_t s = 0; s < scnt; ++s) {
        uint32_t sub_off = loff + read16(tbl + loff + 6u + (size_t)s * 2u);
        if (gsub_subtable_at(b, ltype, lflag, mset, sub_off, inout_idx, req_mask, param, depth)) {
            return true;
        }
        if (b->oom) return false;
    }
    return false;
}

static bool gsub_run_lookup(XF_OtBuf *b, uint16_t lookup_idx, uint32_t req_mask, uint32_t param) {
    const XF_SfntFace *f = b->face;
    const uint8_t *tbl = f->gsub_data;
    uint32_t tbl_len = f->gsub_len;
    if (!tbl || tbl_len < 10u || b->len == 0u) return false;
    uint16_t l_list_off = read16(tbl + 8);
    uint16_t total_l = read16(tbl + l_list_off);
    if (lookup_idx >= total_l || (uint32_t)l_list_off + 2u + (uint32_t)total_l * 2u > tbl_len) return false;
    uint32_t loff = (uint32_t)l_list_off + read16(tbl + l_list_off + 2u + (size_t)lookup_idx * 2u);
    if (loff + 6u > tbl_len) return false;
    uint16_t ltype = read16(tbl + loff);
    uint16_t lflag = read16(tbl + loff + 2u);
    uint16_t scnt  = read16(tbl + loff + 4u);
    uint32_t mset_pos = loff + 6u + (uint32_t)scnt * 2u;
    if (mset_pos + ((lflag & OT_LOOKUP_MARK_FILTER_SET) ? 2u : 0u) > tbl_len) return false;
    uint16_t mset = (lflag & OT_LOOKUP_MARK_FILTER_SET) ? read16(tbl + mset_pos) : 0u;

    /* Check if this is ReverseChainSingleSubst (Type 8, possibly wrapped in Extension Type 7). */
    bool is_rev = (ltype == 8u);
    if (ltype == 7u && scnt > 0u) {
        uint32_t s0 = loff + read16(tbl + loff + 6u);
        if (s0 + 8u <= tbl_len && read16(tbl + s0 + 2u) == 8u) is_rev = true;
    }

    bool changed = false;
    if (is_rev) {
        for (int i = (int)b->len - 1; i >= 0; --i) {
            if (ot_skip_glyph(f, &b->items[i], lflag, mset, req_mask)) continue;
            for (uint16_t s = 0; s < scnt; ++s) {
                uint32_t sub_off = loff + read16(tbl + loff + 6u + (size_t)s * 2u);
                if (ltype == 7u) {
                    if (sub_off + 8u > tbl_len) continue;
                    sub_off += read32(tbl + sub_off + 4u);
                }
                if (sub_off + 6u > tbl_len || read16(tbl + sub_off) != 1u) continue;
                const uint8_t *p = tbl + sub_off;
                uint32_t rem = tbl_len - sub_off;
                int cidx = ot_coverage(tbl, tbl_len, sub_off + read16(p + 2), b->items[i].gid);
                if (cidx < 0) continue;
                uint32_t pos = 4u;
                if (pos + 2u > rem) continue;
                uint16_t bcnt = read16(p + pos); pos += 2u;
                if (pos + (uint32_t)bcnt * 2u + 2u > rem) continue;
                const uint8_t *barr = p + pos; pos += (uint32_t)bcnt * 2u;
                uint16_t lcnt = read16(p + pos); pos += 2u;
                if (pos + (uint32_t)lcnt * 2u + 2u > rem) continue;
                const uint8_t *larr = p + pos; pos += (uint32_t)lcnt * 2u;
                uint16_t gcnt = read16(p + pos); pos += 2u;
                if ((uint32_t)cidx >= gcnt || pos + (uint32_t)gcnt * 2u > rem) continue;

                int back = i, ahead = i;
                bool ok = true;
                for (uint16_t k = 0; k < bcnt; ++k) {
                    back = ot_prev_idx(f, b, back, lflag, mset, 0u);
                    if (back < 0 || ot_coverage(tbl, tbl_len, sub_off + read16(barr + (size_t)k * 2u),
                                                b->items[back].gid) < 0) {
                        ok = false; break;
                    }
                }
                for (uint16_t k = 0; ok && k < lcnt; ++k) {
                    ahead = ot_next_idx(f, b, ahead, lflag, mset, 0u);
                    if (ahead < 0 || ot_coverage(tbl, tbl_len, sub_off + read16(larr + (size_t)k * 2u),
                                                 b->items[ahead].gid) < 0) {
                        ok = false; break;
                    }
                }
                if (ok) {
                    uint16_t ng = read16(p + pos + (size_t)cidx * 2u);
                    if (ng < f->info.num_glyphs) {
                        b->items[i].gid = ng;
                        b->items[i].gclass = classify_glyph(f, ng, 0u);
                        changed = true;
                    }
                    break;
                }
            }
        }
        return changed;
    }

    int i = 0;
    while (i < (int)b->len && !b->oom) {
        int next = i;
        if (gsub_apply_at(b, lookup_idx, &next, req_mask, param, 0)) {
            changed = true;
            i = (next > i) ? next : (i + 1);
        } else {
            ++i;
        }
    }
    return changed;
}

static void gsub_run_plan(XF_OtBuf *b, const XF_PlannedLookup *plan, size_t n, bool has_digests) {
    if (!n || b->len == 0u) return;
    XF_GlyphDigest buf_d = has_digests ? digest_for_buffer(b) : (XF_GlyphDigest){0, 0, 0};
    for (size_t i = 0; i < n && !b->oom; ++i) {
        if (has_digests && !digest_may_have(buf_d, plan[i].digest)) continue;
        if (gsub_run_lookup(b, plan[i].lookup_idx, plan[i].mask, plan[i].param) && has_digests) {
            buf_d = digest_for_buffer(b);
        }
    }
}

static void gsub_run_stage(XF_OtBuf *b, uint8_t stage_id, uint32_t script_tag, uint32_t lang_tag,
                           const XF_FeatReq *reqs, size_t req_cnt) {
    if (!b->face->gsub_data || b->face->gsub_len < 10u || b->len == 0u) return;
    if (stage_id != 0u) {
        bool oom = false;
        XF_OtPlanSlot *slot = ot_get_cached_plan(b->face, false, stage_id, script_tag, lang_tag,
                                                 reqs, req_cnt, &oom);
        if (oom) { b->oom = true; return; }
        if (slot) {
            gsub_run_plan(b, slot->lookups, slot->count, true);
            return;
        }
    }
    XF_PlannedLookup plan[128];
    size_t n = collect_lookups(b->face->gsub_data, b->face->gsub_len, script_tag, lang_tag,
                               reqs, req_cnt, plan, 128u, NULL);
    gsub_run_plan(b, plan, n, false);
}

/* --- GPOS Engine --- */
static uint32_t gpos_value_size(uint16_t vf) {
    uint32_t cnt = 0;
    for (uint16_t m = 1u; m <= 0x0080u; m <<= 1) {
        if (vf & m) cnt += 2u;
    }
    return cnt;
}

static void gpos_apply_value(const XF_SfntFace *f, const uint8_t *tbl, uint32_t tbl_len,
                             uint32_t sub_base, uint32_t val_off, uint16_t vf, XF_OtGlyph *g) {
    if (!vf) return;
    uint32_t sz = gpos_value_size(vf);
    if (val_off + sz > tbl_len) return;
    const uint8_t *p = tbl + val_off;
    if (vf & 0x0001u) { g->x_off_fu += read_i16(p); p += 2u; }
    if (vf & 0x0002u) { g->y_off_fu += read_i16(p); p += 2u; }
    if (vf & 0x0004u) { g->x_adv_fu += read_i16(p); p += 2u; }
    if (vf & 0x0008u) { g->y_adv_fu += read_i16(p); p += 2u; }
    if (vf & 0x0010u) { uint16_t d = read16(p); p += 2u; if (d) g->x_off_fu += gdef_var_delta(f, sub_base + d, tbl, tbl_len); }
    if (vf & 0x0020u) { uint16_t d = read16(p); p += 2u; if (d) g->y_off_fu += gdef_var_delta(f, sub_base + d, tbl, tbl_len); }
    if (vf & 0x0040u) { uint16_t d = read16(p); p += 2u; if (d) g->x_adv_fu += gdef_var_delta(f, sub_base + d, tbl, tbl_len); }
    if (vf & 0x0080u) { uint16_t d = read16(p); p += 2u; if (d) g->y_adv_fu += gdef_var_delta(f, sub_base + d, tbl, tbl_len); }
}

static bool gpos_read_anchor(const XF_SfntFace *f, const uint8_t *tbl, uint32_t tbl_len,
                             uint32_t anchor_off, int32_t *out_x, int32_t *out_y) {
    if (!anchor_off || anchor_off + 6u > tbl_len) return false;
    uint16_t fmt = read16(tbl + anchor_off);
    if (fmt < 1u || fmt > 3u) return false;
    int32_t x = read_i16(tbl + anchor_off + 2u);
    int32_t y = read_i16(tbl + anchor_off + 4u);
    if (fmt == 3u && anchor_off + 10u <= tbl_len) {
        uint16_t dx = read16(tbl + anchor_off + 6u);
        uint16_t dy = read16(tbl + anchor_off + 8u);
        if (dx) x += gdef_var_delta(f, anchor_off + dx, tbl, tbl_len);
        if (dy) y += gdef_var_delta(f, anchor_off + dy, tbl, tbl_len);
    }
    *out_x = x;
    *out_y = y;
    return true;
}

static bool gpos_apply_at(XF_OtBuf *b, uint16_t lookup_idx, int *inout_idx,
                          uint32_t req_mask, int depth);

static bool gpos_subtable_at(XF_OtBuf *b, uint16_t ltype, uint16_t lflag, uint16_t mset,
                             uint32_t sub_off, int *inout_idx, uint32_t req_mask, int depth) {
    const XF_SfntFace *f = b->face;
    const uint8_t *tbl = f->gpos_data;
    uint32_t tbl_len = f->gpos_len;
    int idx = *inout_idx;
    if (idx < 0 || (size_t)idx >= b->len || sub_off + 4u > tbl_len) return false;

    if (ltype == 9u) {
        if (sub_off + 8u > tbl_len || read16(tbl + sub_off) != 1u) return false;
        uint16_t ext_type = read16(tbl + sub_off + 2u);
        uint32_t ext_rel  = read32(tbl + sub_off + 4u);
        if (ext_type == 9u || (uint64_t)sub_off + ext_rel >= tbl_len) return false;
        ltype = ext_type;
        sub_off += ext_rel;
    }

    const uint8_t *p = tbl + sub_off;
    uint32_t rem = tbl_len - sub_off;
    uint16_t fmt = read16(p);

    switch (ltype) {
        case 1u: { /* SinglePos */
            if (rem < 6u) return false;
            int cidx = ot_coverage(tbl, tbl_len, sub_off + read16(p + 2), b->items[idx].gid);
            if (cidx < 0) return false;
            uint16_t vf = read16(p + 4);
            uint32_t vsz = gpos_value_size(vf);
            if (fmt == 1u) {
                gpos_apply_value(f, tbl, tbl_len, sub_off, sub_off + 6u, vf, &b->items[idx]);
                *inout_idx = idx + 1;
                return true;
            }
            if (fmt == 2u) {
                if (rem < 8u) return false;
                uint16_t vcnt = read16(p + 6);
                if ((uint32_t)cidx >= vcnt || 8u + (uint32_t)vcnt * vsz > rem) return false;
                gpos_apply_value(f, tbl, tbl_len, sub_off, sub_off + 8u + (uint32_t)cidx * vsz, vf,
                                 &b->items[idx]);
                *inout_idx = idx + 1;
                return true;
            }
            return false;
        }

        case 2u: { /* PairPos */
            if (rem < 10u) return false;
            int next = ot_next_idx(f, b, idx, lflag, mset, req_mask);
            if (next < 0) return false;
            int cidx = ot_coverage(tbl, tbl_len, sub_off + read16(p + 2), b->items[idx].gid);
            if (cidx < 0) return false;
            uint16_t vf1 = read16(p + 4), vf2 = read16(p + 6);
            uint32_t vs1 = gpos_value_size(vf1), vs2 = gpos_value_size(vf2);
            uint32_t g2 = b->items[next].gid;

            if (fmt == 1u) {
                uint16_t ps_cnt = read16(p + 8);
                if ((uint32_t)cidx >= ps_cnt || 10u + (uint32_t)ps_cnt * 2u > rem) return false;
                uint32_t ps_off = read16(p + 10u + (size_t)cidx * 2u);
                if (ps_off + 2u > rem) return false;
                uint16_t pv_cnt = read16(p + ps_off);
                uint32_t step = 2u + vs1 + vs2;
                if (ps_off + 2u + (uint32_t)pv_cnt * step > rem) return false;
                uint16_t lo = 0, hi = pv_cnt;
                while (lo < hi) {
                    uint16_t mid = (uint16_t)(lo + (hi - lo) / 2u);
                    uint32_t ro = ps_off + 2u + (uint32_t)mid * step;
                    uint16_t sg = read16(p + ro);
                    if (g2 < sg) hi = mid;
                    else if (g2 > sg) lo = (uint16_t)(mid + 1u);
                    else {
                        gpos_apply_value(f, tbl, tbl_len, sub_off, sub_off + ro + 2u, vf1, &b->items[idx]);
                        gpos_apply_value(f, tbl, tbl_len, sub_off, sub_off + ro + 2u + vs1, vf2, &b->items[next]);
                        *inout_idx = vf2 ? (next + 1) : (idx + 1);
                        return true;
                    }
                }
                return false;
            }
            if (fmt == 2u) {
                if (rem < 16u) return false;
                uint16_t cd1_rel = read16(p + 8),  cd2_rel = read16(p + 10);
                uint16_t c1_cnt  = read16(p + 12), c2_cnt  = read16(p + 14);
                uint16_t c1 = ot_classdef(tbl, tbl_len, sub_off + cd1_rel, b->items[idx].gid);
                uint16_t c2 = ot_classdef(tbl, tbl_len, sub_off + cd2_rel, g2);
                uint32_t rec_sz = vs1 + vs2;
                if (c1 >= c1_cnt || c2 >= c2_cnt ||
                    16u + (uint64_t)c1_cnt * c2_cnt * rec_sz > rem) {
                    return false;
                }
                uint32_t ro = 16u + ((uint32_t)c1 * c2_cnt + c2) * rec_sz;
                gpos_apply_value(f, tbl, tbl_len, sub_off, sub_off + ro, vf1, &b->items[idx]);
                gpos_apply_value(f, tbl, tbl_len, sub_off, sub_off + ro + vs1, vf2, &b->items[next]);
                *inout_idx = vf2 ? (next + 1) : (idx + 1);
                return true;
            }
            return false;
        }

        case 3u: { /* CursivePos */
            if (fmt != 1u || rem < 6u) return false;
            int next = ot_next_idx(f, b, idx, lflag, mset, req_mask);
            if (next < 0) return false;
            uint16_t cov_rel = read16(p + 2), ee_cnt = read16(p + 4);
            if (6u + (uint32_t)ee_cnt * 4u > rem) return false;
            int c1 = ot_coverage(tbl, tbl_len, sub_off + cov_rel, b->items[idx].gid);
            int c2 = ot_coverage(tbl, tbl_len, sub_off + cov_rel, b->items[next].gid);
            if (c1 < 0 || c2 < 0 || (uint32_t)c1 >= ee_cnt || (uint32_t)c2 >= ee_cnt) return false;
            uint16_t exit1_rel  = read16(p + 6u + (size_t)c1 * 4u + 2u);
            uint16_t entry2_rel = read16(p + 6u + (size_t)c2 * 4u);
            if (!exit1_rel || !entry2_rel) return false;
            int32_t ex1 = 0, ey1 = 0, en2 = 0, ey2 = 0;
            if (!gpos_read_anchor(f, tbl, tbl_len, sub_off + exit1_rel, &ex1, &ey1) ||
                !gpos_read_anchor(f, tbl, tbl_len, sub_off + entry2_rel, &en2, &ey2)) {
                return false;
            }
            /* Horizontal cursive: adjust advances so Exit1 X meets Entry2 X, and chain Y offset! */
            if (lflag & OT_LOOKUP_RTL) {
                /* In RTL logical order, glyph `idx` sits to the visual RIGHT of `next`:
                 * `next` right edge (`next.x_adv`) meets `idx` origin: Exit1.x (on idx) == Entry2.x - next.x_adv */
                b->items[next].x_adv_fu = en2 + (b->items[next].x_adv_fu - en2);
                int32_t diff_x = ex1 - en2;
                b->items[idx].x_off_fu -= diff_x;
                b->items[idx].x_adv_fu -= diff_x;
                b->items[idx].attach_to = next;
                b->items[idx].anchor_dx_fu = 0;
                b->items[idx].anchor_dy_fu = ey2 - ey1;
            } else {
                b->items[idx].x_adv_fu = ex1 - b->items[idx].x_off_fu;
                b->items[next].x_off_fu = -en2;
                b->items[next].x_adv_fu -= en2;
                b->items[next].attach_to = idx;
                b->items[next].anchor_dx_fu = 0;
                b->items[next].anchor_dy_fu = ey1 - ey2;
            }
            *inout_idx = idx + 1;
            return true;
        }

        case 4u: { /* MarkBasePos */
            if (fmt != 1u || rem < 12u) return false;
            int m_cidx = ot_coverage(tbl, tbl_len, sub_off + read16(p + 2), b->items[idx].gid);
            if (m_cidx < 0) return false;
            /* Search backward for preceding base glyph (skip marks; stop at ligature). */
            int base_idx = -1;
            for (int k = idx - 1; k >= 0; --k) {
                if (b->items[k].is_ignorable) continue;
                if (b->items[k].gclass == 3u) continue;
                if (b->items[k].gclass == 2u) return false;
                base_idx = k;
                break;
            }
            if (base_idx < 0) return false;
            int b_cidx = ot_coverage(tbl, tbl_len, sub_off + read16(p + 4), b->items[base_idx].gid);
            if (b_cidx < 0) return false;

            uint16_t m_cls_cnt = read16(p + 6);
            uint32_t ma_off = sub_off + read16(p + 8);
            uint32_t ba_off = sub_off + read16(p + 10);
            if (ma_off + 2u > tbl_len || ba_off + 2u > tbl_len || !m_cls_cnt) return false;
            uint16_t m_cnt = read16(tbl + ma_off), b_cnt = read16(tbl + ba_off);
            if ((uint32_t)m_cidx >= m_cnt || (uint32_t)b_cidx >= b_cnt ||
                ma_off + 2u + (uint64_t)m_cnt * 4u > tbl_len ||
                ba_off + 2u + (uint64_t)b_cnt * m_cls_cnt * 2u > tbl_len) {
                return false;
            }
            uint16_t m_cls     = read16(tbl + ma_off + 2u + (size_t)m_cidx * 4u);
            uint16_t m_anc_rel = read16(tbl + ma_off + 2u + (size_t)m_cidx * 4u + 2u);
            if (m_cls >= m_cls_cnt || !m_anc_rel) return false;
            uint16_t b_anc_rel = read16(tbl + ba_off + 2u + ((size_t)b_cidx * m_cls_cnt + m_cls) * 2u);
            if (!b_anc_rel) return false;

            int32_t mx = 0, my = 0, bx = 0, by = 0;
            if (!gpos_read_anchor(f, tbl, tbl_len, ma_off + m_anc_rel, &mx, &my) ||
                !gpos_read_anchor(f, tbl, tbl_len, ba_off + b_anc_rel, &bx, &by)) {
                return false;
            }
            b->items[idx].attach_to = base_idx;
            b->items[idx].anchor_dx_fu = bx - mx;
            b->items[idx].anchor_dy_fu = by - my;
            *inout_idx = idx + 1;
            return true;
        }

        case 5u: { /* MarkLigPos */
            if (fmt != 1u || rem < 12u) return false;
            int m_cidx = ot_coverage(tbl, tbl_len, sub_off + read16(p + 2), b->items[idx].gid);
            if (m_cidx < 0) return false;
            int lig_idx = -1;
            for (int k = idx - 1; k >= 0; --k) {
                if (b->items[k].is_ignorable || b->items[k].gclass == 3u) continue;
                if (b->items[k].gclass == 2u) lig_idx = k;
                break;
            }
            if (lig_idx < 0) return false;
            int l_cidx = ot_coverage(tbl, tbl_len, sub_off + read16(p + 4), b->items[lig_idx].gid);
            if (l_cidx < 0) return false;

            uint16_t m_cls_cnt = read16(p + 6);
            uint32_t ma_off = sub_off + read16(p + 8);
            uint32_t la_off = sub_off + read16(p + 10);
            if (ma_off + 2u > tbl_len || la_off + 2u > tbl_len || !m_cls_cnt) return false;
            uint16_t m_cnt = read16(tbl + ma_off), l_cnt = read16(tbl + la_off);
            if ((uint32_t)m_cidx >= m_cnt || (uint32_t)l_cidx >= l_cnt ||
                ma_off + 2u + (uint64_t)m_cnt * 4u > tbl_len ||
                la_off + 2u + (uint64_t)l_cnt * 2u > tbl_len) {
                return false;
            }
            uint16_t m_cls     = read16(tbl + ma_off + 2u + (size_t)m_cidx * 4u);
            uint16_t m_anc_rel = read16(tbl + ma_off + 2u + (size_t)m_cidx * 4u + 2u);
            if (m_cls >= m_cls_cnt || !m_anc_rel) return false;

            uint32_t latt_off = la_off + read16(tbl + la_off + 2u + (size_t)l_cidx * 2u);
            if (latt_off + 2u > tbl_len) return false;
            uint16_t comp_cnt = read16(tbl + latt_off);
            if (!comp_cnt || latt_off + 2u + (uint64_t)comp_cnt * m_cls_cnt * 2u > tbl_len) return false;
            uint16_t comp = (b->items[idx].lig_id == b->items[lig_idx].lig_id && b->items[idx].lig_id != 0u)
                ? b->items[idx].lig_comp : (uint16_t)(comp_cnt - 1u);
            if (comp >= comp_cnt) comp = (uint16_t)(comp_cnt - 1u);
            uint16_t l_anc_rel = read16(tbl + latt_off + 2u + ((size_t)comp * m_cls_cnt + m_cls) * 2u);
            if (!l_anc_rel) return false;

            int32_t mx = 0, my = 0, bx = 0, by = 0;
            if (!gpos_read_anchor(f, tbl, tbl_len, ma_off + m_anc_rel, &mx, &my) ||
                !gpos_read_anchor(f, tbl, tbl_len, latt_off + l_anc_rel, &bx, &by)) {
                return false;
            }
            b->items[idx].attach_to = lig_idx;
            b->items[idx].anchor_dx_fu = bx - mx;
            b->items[idx].anchor_dy_fu = by - my;
            *inout_idx = idx + 1;
            return true;
        }

        case 6u: { /* MarkMarkPos */
            if (fmt != 1u || rem < 12u) return false;
            int m1_cidx = ot_coverage(tbl, tbl_len, sub_off + read16(p + 2), b->items[idx].gid);
            if (m1_cidx < 0) return false;
            int m2_idx = -1;
            for (int k = idx - 1; k >= 0; --k) {
                if (b->items[k].is_ignorable) continue;
                if (b->items[k].gclass != 3u) break; /* Must stay in same base cluster! */
                if (!ot_skip_glyph(f, &b->items[k], lflag, mset, 0u)) {
                    if (b->items[idx].lig_id == b->items[k].lig_id &&
                        b->items[idx].lig_comp == b->items[k].lig_comp) {
                        m2_idx = k;
                        break;
                    }
                }
            }
            if (m2_idx < 0) return false;
            int m2_cidx = ot_coverage(tbl, tbl_len, sub_off + read16(p + 4), b->items[m2_idx].gid);
            if (m2_cidx < 0) return false;

            uint16_t m_cls_cnt = read16(p + 6);
            uint32_t m1a_off = sub_off + read16(p + 8);
            uint32_t m2a_off = sub_off + read16(p + 10);
            if (m1a_off + 2u > tbl_len || m2a_off + 2u > tbl_len || !m_cls_cnt) return false;
            uint16_t m1_cnt = read16(tbl + m1a_off), m2_cnt = read16(tbl + m2a_off);
            if ((uint32_t)m1_cidx >= m1_cnt || (uint32_t)m2_cidx >= m2_cnt ||
                m1a_off + 2u + (uint64_t)m1_cnt * 4u > tbl_len ||
                m2a_off + 2u + (uint64_t)m2_cnt * m_cls_cnt * 2u > tbl_len) {
                return false;
            }
            uint16_t m_cls      = read16(tbl + m1a_off + 2u + (size_t)m1_cidx * 4u);
            uint16_t m1_anc_rel = read16(tbl + m1a_off + 2u + (size_t)m1_cidx * 4u + 2u);
            if (m_cls >= m_cls_cnt || !m1_anc_rel) return false;
            uint16_t m2_anc_rel = read16(tbl + m2a_off + 2u + ((size_t)m2_cidx * m_cls_cnt + m_cls) * 2u);
            if (!m2_anc_rel) return false;

            int32_t mx = 0, my = 0, bx = 0, by = 0;
            if (!gpos_read_anchor(f, tbl, tbl_len, m1a_off + m1_anc_rel, &mx, &my) ||
                !gpos_read_anchor(f, tbl, tbl_len, m2a_off + m2_anc_rel, &bx, &by)) {
                return false;
            }
            b->items[idx].attach_to = m2_idx;
            b->items[idx].anchor_dx_fu = bx - mx;
            b->items[idx].anchor_dy_fu = by - my;
            *inout_idx = idx + 1;
            return true;
        }

        case 7u: /* ContextPos */
        case 8u: { /* ChainContextPos */
            if (depth >= OT_MAX_RECURSION) return false;
            int match_pos[32];
            int icnt = 0;
            uint32_t rec_off = 0;
            uint16_t rec_cnt = 0;
            if (!match_context_subtable(f, tbl, tbl_len, sub_off, ltype == 8u,
                                        lflag, mset, req_mask, b, idx,
                                        match_pos, &icnt, &rec_off, &rec_cnt)) {
                return false;
            }
            for (uint16_t r = 0; r < rec_cnt; ++r) {
                uint16_t seq_idx    = read16(tbl + rec_off + (size_t)r * 4u);
                uint16_t nested_idx = read16(tbl + rec_off + (size_t)r * 4u + 2u);
                if (seq_idx >= (uint16_t)icnt) continue;
                int dummy = match_pos[seq_idx];
                (void)gpos_apply_at(b, nested_idx, &dummy, 0u, depth + 1);
            }
            *inout_idx = match_pos[icnt - 1] + 1;
            return true;
        }

        default:
            return false;
    }
}

static bool gpos_apply_at(XF_OtBuf *b, uint16_t lookup_idx, int *inout_idx,
                          uint32_t req_mask, int depth) {
    const XF_SfntFace *f = b->face;
    const uint8_t *tbl = f->gpos_data;
    uint32_t tbl_len = f->gpos_len;
    uint16_t l_list_off = read16(tbl + 8);
    uint16_t total_l = read16(tbl + l_list_off);
    if (lookup_idx >= total_l || (uint32_t)l_list_off + 2u + (uint32_t)total_l * 2u > tbl_len) {
        return false;
    }
    uint32_t loff = (uint32_t)l_list_off + read16(tbl + l_list_off + 2u + (size_t)lookup_idx * 2u);
    if (loff + 6u > tbl_len) return false;
    uint16_t ltype = read16(tbl + loff);
    uint16_t lflag = read16(tbl + loff + 2u);
    uint16_t scnt  = read16(tbl + loff + 4u);
    uint32_t mset_pos = loff + 6u + (uint32_t)scnt * 2u;
    if (mset_pos + ((lflag & OT_LOOKUP_MARK_FILTER_SET) ? 2u : 0u) > tbl_len) return false;
    uint16_t mset = (lflag & OT_LOOKUP_MARK_FILTER_SET) ? read16(tbl + mset_pos) : 0u;

    if (*inout_idx < 0 || (size_t)(*inout_idx) >= b->len) return false;
    if (ot_skip_glyph(f, &b->items[*inout_idx], lflag, mset, req_mask)) return false;

    for (uint16_t s = 0; s < scnt; ++s) {
        uint32_t sub_off = loff + read16(tbl + loff + 6u + (size_t)s * 2u);
        if (gpos_subtable_at(b, ltype, lflag, mset, sub_off, inout_idx, req_mask, depth)) {
            return true;
        }
    }
    return false;
}

static void gpos_run_plan(XF_OtBuf *b, const XF_PlannedLookup *plan, size_t n, bool has_digests) {
    if (!n || b->len == 0u) return;
    XF_GlyphDigest buf_d = has_digests ? digest_for_buffer(b) : (XF_GlyphDigest){0, 0, 0};
    for (size_t p = 0; p < n; ++p) {
        if (has_digests && !digest_may_have(buf_d, plan[p].digest)) continue;
        int i = 0;
        while (i < (int)b->len) {
            int next = i;
            if (gpos_apply_at(b, plan[p].lookup_idx, &next, plan[p].mask, 0)) {
                i = (next > i) ? next : (i + 1);
            } else {
                ++i;
            }
        }
    }
}

static size_t gpos_run_stage(XF_OtBuf *b, uint8_t stage_id, uint32_t script_tag, uint32_t lang_tag,
                             const XF_FeatReq *reqs, size_t req_cnt, bool *out_has_kern) {
    if (out_has_kern) *out_has_kern = false;
    if (!b->face->gpos_data || b->face->gpos_len < 10u || b->len == 0u) return 0u;
    if (stage_id != 0u) {
        bool oom = false;
        XF_OtPlanSlot *slot = ot_get_cached_plan(b->face, true, stage_id, script_tag, lang_tag,
                                                 reqs, req_cnt, &oom);
        if (oom) { b->oom = true; return 0u; }
        if (slot) {
            if (out_has_kern) *out_has_kern = slot->has_kern;
            gpos_run_plan(b, slot->lookups, slot->count, true);
            return slot->count;
        }
    }
    XF_PlannedLookup plan[128];
    size_t n = collect_lookups(b->face->gpos_data, b->face->gpos_len, script_tag, lang_tag,
                               reqs, req_cnt, plan, 128u, out_has_kern);
    gpos_run_plan(b, plan, n, false);
    return n;
}

/* --- Script Shapers (Arabic Joining, Devanagari/Indic Syllables, Default/Latin/CJK) --- */
enum {
    MASK_GLOBAL = 1u << 0,
    MASK_ISOL   = 1u << 1,
    MASK_INIT   = 1u << 2,
    MASK_MEDI   = 1u << 3,
    MASK_FINA   = 1u << 4,
    MASK_RPHF   = 1u << 5,
    MASK_HALF   = 1u << 6,
    MASK_PREF   = 1u << 7,
    MASK_BLWF   = 1u << 8,
    MASK_PSTF   = 1u << 9,
    MASK_USER0  = 1u << 12
};

static bool is_variation_selector(uint32_t cp) {
    return (cp >= 0xFE00u && cp <= 0xFE0Fu) || (cp >= 0xE0100u && cp <= 0xE01EFu);
}

static bool is_arabic_joining_script(uint32_t s_low) {
    return s_low == XF_TAG('a','r','a','b') || s_low == XF_TAG('s','y','r','c') ||
           s_low == XF_TAG('n','k','o',' ') || s_low == XF_TAG('m','a','n','d') ||
           s_low == XF_TAG('m','o','n','g') || s_low == XF_TAG('a','d','l','m') ||
           s_low == XF_TAG('r','o','h','g');
}

static uint32_t arabic_join_mask_at(const uint32_t *text, size_t context_len, size_t pos) {
    uint8_t cur_jt = xf_unicode_joining_type(text[pos]);
    if (cur_jt == XF_JT_U || cur_jt == XF_JT_T || cur_jt == XF_JT_C) return MASK_ISOL;

    uint8_t prev_jt = XF_JT_U;
    for (size_t p = pos; p > 0u; ) {
        --p;
        uint8_t jt = xf_unicode_joining_type(text[p]);
        if (jt != XF_JT_T) { prev_jt = jt; break; }
    }
    uint8_t next_jt = XF_JT_U;
    for (size_t n = pos + 1u; n < context_len; ++n) {
        uint8_t jt = xf_unicode_joining_type(text[n]);
        if (jt != XF_JT_T) { next_jt = jt; break; }
    }

    bool prev_can = (prev_jt == XF_JT_D || prev_jt == XF_JT_L || prev_jt == XF_JT_C);
    bool cur_prev = (cur_jt == XF_JT_D || cur_jt == XF_JT_R);
    bool cur_next = (cur_jt == XF_JT_D || cur_jt == XF_JT_L);
    bool next_can = (next_jt == XF_JT_D || next_jt == XF_JT_R || next_jt == XF_JT_C);

    bool j_prev = prev_can && cur_prev;
    bool j_next = cur_next && next_can;
    if (j_prev && j_next) return MASK_MEDI;
    if (j_prev)           return MASK_FINA;
    if (j_next)           return MASK_INIT;
    return MASK_ISOL;
}

static void shape_indic_devanagari(XF_OtBuf *b, uint32_t script_tag, uint32_t lang_tag) {
    /* Tag Devanagari categories & merge syllable clusters before GSUB. */
    for (size_t i = 0; i < b->len; ++i) {
        b->items[i].deva_cat = xf_unicode_deva_cat(b->items[i].cp);
    }

    /* Group syllables: (C [Nukta] Virama)* C [Nukta] (Matra / Bindu / Visarga / Tone / Halant)*
     * or V_Indep (Bindu / Visarga / Tone)*. */
    size_t s = 0;
    while (s < b->len) {
        uint8_t cat0 = b->items[s].deva_cat;
        uint8_t insc0 = cat0 & 0x0Fu;
        size_t e = s + 1u;
        if (insc0 == 1u) { /* Consonant */
            for (;;) {
                if (e < b->len && (b->items[e].deva_cat & 0x0Fu) == 5u) ++e; /* Nukta */
                if (e < b->len && (b->items[e].deva_cat & 0x0Fu) == 4u) {    /* Virama */
                    ++e;
                    if (e < b->len && (b->items[e].cp == 0x200Cu || b->items[e].cp == 0x200Du)) ++e;
                    if (e < b->len && (b->items[e].deva_cat & 0x0Fu) == 1u) {
                        ++e;
                        continue;
                    }
                }
                break;
            }
            while (e < b->len) {
                uint8_t sc = b->items[e].deva_cat & 0x0Fu;
                if (sc == 3u || sc == 4u || sc == 5u || sc == 6u || sc == 7u || sc == 8u ||
                    b->items[e].gclass == 3u) {
                    ++e;
                } else break;
            }
        } else if (insc0 == 2u) { /* Independent vowel */
            while (e < b->len) {
                uint8_t sc = b->items[e].deva_cat & 0x0Fu;
                if (sc == 5u || sc == 6u || sc == 7u || sc == 8u || b->items[e].gclass == 3u) ++e;
                else break;
            }
        }

        uint32_t syl_cluster = b->items[s].cluster;
        for (size_t k = s; k < e; ++k) b->items[k].cluster = syl_cluster;

        /* Identify Reph (initial Ra U+0930 + Virama U+094D before another consonant, without ZWJ)
         * and pre-base half-consonants (C + Virama before final base consonant). */
        size_t last_base = s;
        for (size_t k = s; k < e; ++k) {
            if ((b->items[k].deva_cat & 0x0Fu) == 1u) last_base = k;
        }
        bool has_reph = (e - s >= 3u && b->items[s].cp == 0x0930u &&
                         b->items[s + 1u].cp == 0x094Du &&
                         b->items[s + 2u].cp != 0x200Du && b->items[s + 2u].cp != 0x200Cu &&
                         last_base >= s + 2u);
        if (has_reph) {
            b->items[s].mask      |= MASK_RPHF;
            b->items[s + 1u].mask |= MASK_RPHF;
        }
        for (size_t k = has_reph ? (s + 2u) : s; k < last_base; ++k) {
            uint8_t sc = b->items[k].deva_cat & 0x0Fu;
            if (sc == 1u || sc == 4u || sc == 5u || b->items[k].cp == 0x200Du) {
                b->items[k].mask |= MASK_HALF;
            }
        }
        for (size_t k = last_base + 1u; k < e; ++k) {
            uint8_t sc = b->items[k].deva_cat & 0x0Fu;
            if (sc == 1u || sc == 4u) b->items[k].mask |= (MASK_BLWF | MASK_PSTF | MASK_PREF);
        }
        s = e;
    }

    const XF_FeatReq stage1[] = {
        { XF_TAG('l','o','c','l'), MASK_GLOBAL, 0 },
        { XF_TAG('c','c','m','p'), MASK_GLOBAL, 0 },
        { XF_TAG('n','u','k','t'), MASK_GLOBAL, 0 },
        { XF_TAG('a','k','h','n'), MASK_GLOBAL, 0 },
    };
    gsub_run_stage(b, OT_STAGE_DEVA_1, script_tag, lang_tag, stage1, sizeof(stage1) / sizeof(stage1[0]));
    if (b->oom) return;

    const XF_FeatReq stage_reph[] = { { XF_TAG('r','p','h','f'), MASK_RPHF, 0 } };
    gsub_run_stage(b, OT_STAGE_DEVA_REPH, script_tag, lang_tag, stage_reph, 1u);
    if (b->oom) return;

    const XF_FeatReq stage2[] = {
        { XF_TAG('r','k','r','f'), MASK_GLOBAL, 0 },
        { XF_TAG('p','r','e','f'), MASK_PREF,   0 },
        { XF_TAG('b','l','w','f'), MASK_BLWF | MASK_GLOBAL, 0 },
        { XF_TAG('h','a','l','f'), MASK_HALF,   0 },
        { XF_TAG('p','s','t','f'), MASK_PSTF | MASK_GLOBAL, 0 },
        { XF_TAG('v','a','t','u'), MASK_GLOBAL, 0 },
        { XF_TAG('c','j','c','t'), MASK_GLOBAL, 0 },
    };
    gsub_run_stage(b, OT_STAGE_DEVA_2, script_tag, lang_tag, stage2, sizeof(stage2) / sizeof(stage2[0]));
    if (b->oom) return;

    /* Reorder within each syllable cluster:
     * 1) Pre-base matra (InPC == Left == 2, e.g. U+093F) moves to start of syllable;
     * 2) Substituted single-glyph Reph (MASK_RPHF) moves to end of syllable (after post-base matras). */
    s = 0;
    while (s < b->len) {
        size_t e = s + 1u;
        while (e < b->len && b->items[e].cluster == b->items[s].cluster) ++e;
        if (e - s > 1u) {
            /* Move any InPC == Left (2) vowel matra to position `s` (or after initial Reph before moving Reph). */
            for (size_t k = s + 1u; k < e; ++k) {
                uint8_t inpc = b->items[k].deva_cat >> 4;
                uint8_t insc = b->items[k].deva_cat & 0x0Fu;
                if (insc == 3u && inpc == 2u) {
                    XF_OtGlyph matra = b->items[k];
                    memmove(&b->items[s + 1u], &b->items[s], (k - s) * sizeof(XF_OtGlyph));
                    b->items[s] = matra;
                }
            }
            /* If a single substituted Reph glyph sits at the start (or right after pre-base matra),
             * move it to the end of the syllable (before final bindu/visarga). */
            for (size_t k = s; k < e; ++k) {
                if ((b->items[k].mask & MASK_RPHF) &&
                    !(k + 1u < e && (b->items[k + 1u].mask & MASK_RPHF))) {
                    size_t dst = e - 1u;
                    while (dst > k) {
                        uint8_t sc = b->items[dst].deva_cat & 0x0Fu;
                        if (sc == 6u || sc == 7u || sc == 8u) --dst;
                        else break;
                    }
                    if (dst > k) {
                        XF_OtGlyph reph = b->items[k];
                        memmove(&b->items[k], &b->items[k + 1u], (dst - k) * sizeof(XF_OtGlyph));
                        b->items[dst] = reph;
                    }
                    break;
                }
            }
        }
        s = e;
    }

    const XF_FeatReq stage3[] = {
        { XF_TAG('p','r','e','s'), MASK_GLOBAL, 0 },
        { XF_TAG('a','b','v','s'), MASK_GLOBAL, 0 },
        { XF_TAG('b','l','w','s'), MASK_GLOBAL, 0 },
        { XF_TAG('p','s','t','s'), MASK_GLOBAL, 0 },
        { XF_TAG('h','a','l','n'), MASK_GLOBAL, 0 },
        { XF_TAG('c','a','l','t'), MASK_GLOBAL, 0 },
        { XF_TAG('l','i','g','a'), MASK_GLOBAL, 0 },
    };
    gsub_run_stage(b, OT_STAGE_DEVA_3, script_tag, lang_tag, stage3, sizeof(stage3) / sizeof(stage3[0]));
}

XF_SfntStatus xf_sfnt_shape32(XF_SfntFace *face, int32_t size_26_6,
                              const uint32_t *text, size_t context_len,
                              size_t item_offset, size_t item_len,
                              bool rtl, uint32_t script_tag, const char *lang,
                              uint32_t flags,
                              const XF_SfntFeature *features, size_t feature_count,
                              XF_ShapedGlyph **out_glyphs, size_t *out_count) {
    (void)flags;
    if (out_glyphs) *out_glyphs = NULL;
    if (out_count) *out_count = 0u;
    if (!face || !out_glyphs || !out_count || (!text && context_len) ||
        item_offset > context_len || item_len > context_len - item_offset) {
        return XF_SFNT_ERR_INVALID;
    }
    if (item_len == 0u) return XF_SFNT_OK;

    XF_SfntStatus st = ensure_ot(face);
    if (st != XF_SFNT_OK) return st;

    uint32_t space_gid = 0u;
    st = xf_sfnt_glyph_index(face, 0x0020u, 0u, &space_gid);
    if (st != XF_SFNT_OK) return st;

    XF_OtGlyph stack_items[64];
    XF_OtBuf buf = {
        .face = face,
        .items = stack_items,
        .len = 0u,
        .cap = 64u,
        .next_lig_id = 0u,
        .on_stack = true,
        .oom = false
    };
    if (item_len > 64u && !ot_buf_reserve(&buf, item_len)) {
        return XF_SFNT_ERR_NOMEM;
    }

    uint32_t s_low = norm_script_tag(script_tag);
    bool is_arab = is_arabic_joining_script(s_low);
    bool is_deva = (s_low == XF_TAG('d','e','v','a'));
    uint32_t lang_tag = lang_to_ot_tag(lang);
    bool any_non_ascii = false;
    bool any_mark = false;

    /* 1. Build initial buffer from text[item_offset .. item_offset + item_len),
     * handling UVS selectors, Arabic context joining masks, and BiDi mirroring. */
    for (size_t k = 0; k < item_len; ++k) {
        size_t pos = item_offset + k;
        uint32_t cp = text[pos];
        uint32_t cluster = (uint32_t)pos;

        if (cp >= 0x20u && cp <= 0x7Eu && !rtl && !is_arab &&
            !(k + 1u < item_len && text[pos + 1u] >= 0xFE00u && is_variation_selector(text[pos + 1u]))) {
            uint32_t gid = 0u;
            st = xf_sfnt_glyph_index(face, cp, 0u, &gid);
            if (st != XF_SFNT_OK) { ot_buf_free(&buf); return st; }
            uint16_t gc = gdef_glyph_class(face, gid);
            if (gc == 0u) gc = 1u;
            if (gc == 3u) any_mark = true;
            buf.items[buf.len++] = (XF_OtGlyph){
                .cp = cp,
                .gid = gid,
                .cluster = cluster,
                .mask = MASK_GLOBAL,
                .gclass = gc,
                .attach_to = -1
            };
            continue;
        }

        if (cp >= 0x80u || cp < 0x20u) any_non_ascii = true;

        if (k + 1u < item_len && is_variation_selector(text[pos + 1u])) {
            uint32_t vs = text[pos + 1u];
            any_non_ascii = true;
            uint32_t uvs_gid = 0u;
            st = xf_sfnt_glyph_index(face, rtl ? xf_unicode_mirror(cp) : cp, vs, &uvs_gid);
            if (st != XF_SFNT_OK) { ot_buf_free(&buf); return st; }
            if (!uvs_gid) {
                st = xf_sfnt_glyph_index(face, rtl ? xf_unicode_mirror(cp) : cp, 0u, &uvs_gid);
                if (st != XF_SFNT_OK) { ot_buf_free(&buf); return st; }
            }
            uint32_t jmask = is_arab ? arabic_join_mask_at(text, context_len, pos) : 0u;
            uint16_t gc = classify_glyph(face, uvs_gid, cp);
            if (gc == 3u) any_mark = true;
            buf.items[buf.len++] = (XF_OtGlyph){
                .cp = cp, .gid = uvs_gid, .cluster = cluster,
                .mask = MASK_GLOBAL | jmask,
                .gclass = gc,
                .attach_to = -1
            };
            ++k; /* Consume variation selector into base cluster! */
            continue;
        }

        uint32_t mapped_cp = rtl ? xf_unicode_mirror(cp) : cp;
        bool ign = xf_unicode_is_format_cf(cp) || is_variation_selector(cp);
        uint32_t gid = 0u;
        st = xf_sfnt_glyph_index(face, mapped_cp, 0u, &gid);
        if (st != XF_SFNT_OK) { ot_buf_free(&buf); return st; }

        uint32_t jmask = is_arab ? arabic_join_mask_at(text, context_len, pos) : 0u;
        uint16_t gc = classify_glyph(face, gid, mapped_cp);
        if (gc == 3u) any_mark = true;
        buf.items[buf.len++] = (XF_OtGlyph){
            .cp = mapped_cp,
            .gid = gid,
            .cluster = cluster,
            .mask = MASK_GLOBAL | jmask,
            .gclass = gc,
            .is_ignorable = ign,
            .attach_to = -1
        };
    }

    /* 2. Canonical combining mark ordering (by ccc) + canonical NFC composition
     * when composed scalar exists in face's cmap! Skip for pure printable ASCII. */
    if (any_non_ascii) {
        for (size_t i = 0; i < buf.len; ) {
            if (xf_unicode_ccc(buf.items[i].cp) != 0u) { ++i; continue; }
            size_t j = i + 1u;
            while (j < buf.len && xf_unicode_ccc(buf.items[j].cp) != 0u) {
                buf.items[j].cluster = buf.items[i].cluster;
                ++j;
            }
            for (size_t a = i + 2u; a < j; ++a) {
                XF_OtGlyph key = buf.items[a];
                uint8_t kccc = xf_unicode_ccc(key.cp);
                size_t b = a;
                while (b > i + 1u && xf_unicode_ccc(buf.items[b - 1u].cp) > kccc) {
                    buf.items[b] = buf.items[b - 1u];
                    --b;
                }
                buf.items[b] = key;
            }
            int last_ccc = -1;
            for (size_t m = i + 1u; m < j; ) {
                uint8_t mccc = xf_unicode_ccc(buf.items[m].cp);
                uint32_t composed = 0u;
                if ((last_ccc < 0 || last_ccc < (int)mccc) &&
                    xf_unicode_compose(buf.items[i].cp, buf.items[m].cp, &composed)) {
                    uint32_t cgid = 0u;
                    st = xf_sfnt_glyph_index(face, composed, 0u, &cgid);
                    if (st != XF_SFNT_OK) { ot_buf_free(&buf); return st; }
                    if (cgid != 0u) {
                        buf.items[i].cp = composed;
                        buf.items[i].gid = cgid;
                        buf.items[i].gclass = classify_glyph(face, cgid, composed);
                        buf.items[i].is_ignorable = false;
                        if (m + 1u < buf.len) {
                            memmove(&buf.items[m], &buf.items[m + 1u],
                                    (buf.len - (m + 1u)) * sizeof(XF_OtGlyph));
                        }
                        --buf.len;
                        --j;
                        continue;
                    }
                }
                last_ccc = (int)mccc;
                ++m;
            }
            while (i + 1u < buf.len && xf_unicode_ccc(buf.items[i + 1u].cp) == 0u) {
                uint32_t composed = 0u;
                if (!xf_unicode_compose(buf.items[i].cp, buf.items[i + 1u].cp, &composed)) break;
                uint32_t cgid = 0u;
                st = xf_sfnt_glyph_index(face, composed, 0u, &cgid);
                if (st != XF_SFNT_OK) { ot_buf_free(&buf); return st; }
                if (!cgid) break;
                buf.items[i].cp = composed;
                buf.items[i].gid = cgid;
                buf.items[i].gclass = classify_glyph(face, cgid, composed);
                if (i + 2u < buf.len) {
                    memmove(&buf.items[i + 1u], &buf.items[i + 2u],
                            (buf.len - (i + 2u)) * sizeof(XF_OtGlyph));
                }
                --buf.len;
                if (j > i + 1u) --j;
            }
            i = (j > i + 1u) ? j : (i + 1u);
        }
    }

    /* Merge any remaining non-zero-ccc or GDEF marks into their preceding starter's cluster. */
    if (any_non_ascii || any_mark) {
        for (size_t i = 1u; i < buf.len; ++i) {
            if (buf.items[i].gclass == 3u || xf_unicode_is_mark(buf.items[i].cp) ||
                buf.items[i].cluster < buf.items[i - 1u].cluster) {
                buf.items[i].cluster = buf.items[i - 1u].cluster;
            }
        }
    }

    /* Apply optional user feature bitmasks (up to 16 custom features). */
    XF_FeatReq user_reqs[16];
    size_t user_cnt = 0u;
    bool disable_liga = false;
    bool disable_kern = false;
    for (size_t uf = 0; uf < feature_count && user_cnt < 16u; ++uf) {
        const XF_SfntFeature *ft = &features[uf];
        if (ft->value == 0u) {
            if (ft->tag == XF_TAG('l','i','g','a') && ft->start == 0u && ft->end >= item_len) {
                disable_liga = true;
            }
            if (ft->tag == XF_TAG('k','e','r','n') && ft->start == 0u && ft->end >= item_len) {
                disable_kern = true;
            }
            continue;
        }
        uint32_t bit = MASK_USER0 << user_cnt;
        for (size_t i = 0; i < buf.len; ++i) {
            uint32_t rel = buf.items[i].cluster - (uint32_t)item_offset;
            if (rel >= ft->start && rel < ft->end) buf.items[i].mask |= bit;
        }
        user_reqs[user_cnt++] = (XF_FeatReq){ .tag = ft->tag, .mask = bit, .param = ft->value };
    }

    /* 3. GSUB Shaping by Script. */
    if (face->gsub_data && face->gsub_len >= 10u) {
        if (is_deva) {
            shape_indic_devanagari(&buf, script_tag, lang_tag);
        } else if (is_arab) {
            const XF_FeatReq s1[] = {
                { XF_TAG('l','o','c','l'), MASK_GLOBAL, 0 },
                { XF_TAG('c','c','m','p'), MASK_GLOBAL, 0 },
            };
            gsub_run_stage(&buf, OT_STAGE_ARAB_1, script_tag, lang_tag, s1, 2u);
            const XF_FeatReq s2[] = {
                { XF_TAG('i','s','o','l'), MASK_ISOL, 0 },
                { XF_TAG('f','i','n','a'), MASK_FINA, 0 },
                { XF_TAG('f','i','n','2'), MASK_FINA, 0 },
                { XF_TAG('f','i','n','3'), MASK_FINA, 0 },
                { XF_TAG('m','e','d','i'), MASK_MEDI, 0 },
                { XF_TAG('m','e','d','2'), MASK_MEDI, 0 },
                { XF_TAG('i','n','i','t'), MASK_INIT, 0 },
            };
            gsub_run_stage(&buf, OT_STAGE_ARAB_2, script_tag, lang_tag, s2, sizeof(s2) / sizeof(s2[0]));
            XF_FeatReq s3[24];
            size_t n3 = 0;
            s3[n3++] = (XF_FeatReq){ XF_TAG('r','l','i','g'), MASK_GLOBAL, 0 };
            s3[n3++] = (XF_FeatReq){ XF_TAG('r','c','l','t'), MASK_GLOBAL, 0 };
            s3[n3++] = (XF_FeatReq){ XF_TAG('c','a','l','t'), MASK_GLOBAL, 0 };
            if (!disable_liga) s3[n3++] = (XF_FeatReq){ XF_TAG('l','i','g','a'), MASK_GLOBAL, 0 };
            for (size_t u = 0; u < user_cnt; ++u) s3[n3++] = user_reqs[u];
            uint8_t arab3_id = user_cnt ? 0u : (disable_liga ? OT_STAGE_ARAB_3_NOLIGA : OT_STAGE_ARAB_3_LIGA);
            gsub_run_stage(&buf, arab3_id, script_tag, lang_tag, s3, n3);
        } else {
            XF_FeatReq std_reqs[28];
            size_t nr = 0;
            std_reqs[nr++] = (XF_FeatReq){ XF_TAG('l','o','c','l'), MASK_GLOBAL, 0 };
            std_reqs[nr++] = (XF_FeatReq){ XF_TAG('c','c','m','p'), MASK_GLOBAL, 0 };
            std_reqs[nr++] = (XF_FeatReq){ XF_TAG('l','j','m','o'), MASK_GLOBAL, 0 };
            std_reqs[nr++] = (XF_FeatReq){ XF_TAG('v','j','m','o'), MASK_GLOBAL, 0 };
            std_reqs[nr++] = (XF_FeatReq){ XF_TAG('t','j','m','o'), MASK_GLOBAL, 0 };
            std_reqs[nr++] = (XF_FeatReq){ XF_TAG('r','l','i','g'), MASK_GLOBAL, 0 };
            if (!disable_liga) {
                std_reqs[nr++] = (XF_FeatReq){ XF_TAG('l','i','g','a'), MASK_GLOBAL, 0 };
                std_reqs[nr++] = (XF_FeatReq){ XF_TAG('c','l','i','g'), MASK_GLOBAL, 0 };
            }
            std_reqs[nr++] = (XF_FeatReq){ XF_TAG('c','a','l','t'), MASK_GLOBAL, 0 };
            for (size_t u = 0; u < user_cnt; ++u) std_reqs[nr++] = user_reqs[u];
            uint8_t std_id = user_cnt ? 0u : (disable_liga ? OT_STAGE_STD_NOLIGA : OT_STAGE_STD_LIGA);
            gsub_run_stage(&buf, std_id, script_tag, lang_tag, std_reqs, nr);
        }
        if (buf.oom) {
            ot_buf_free(&buf);
            return XF_SFNT_ERR_NOMEM;
        }
    }

    /* 4. Replace remaining default-ignorable format glyphs with zero-width space,
     * enforce monotone clusters, and load design-unit advances. */
    for (size_t i = 0; i < buf.len; ++i) {
        if (i > 0u && buf.items[i].cluster < buf.items[i - 1u].cluster) {
            buf.items[i].cluster = buf.items[i - 1u].cluster;
        }
        if (buf.items[i].is_ignorable) {
            buf.items[i].gid = space_gid;
            buf.items[i].zero_advance = true;
            buf.items[i].x_adv_fu = 0;
            continue;
        }
        if (buf.items[i].gclass == 3u) {
            buf.items[i].zero_advance = true;
            buf.items[i].x_adv_fu = 0;
            continue;
        }
        int32_t adv = 0;
        st = xf_sfnt_glyph_advance(face, buf.items[i].gid, &adv);
        if (st != XF_SFNT_OK) { ot_buf_free(&buf); return st; }
        buf.items[i].x_adv_fu = adv;
    }

    /* 5. GPOS Positioning (or legacy 'kern' fallback when GPOS has no kerning lookups). */
    bool has_gpos_kern = false;
    if (face->gpos_data && face->gpos_len >= 10u) {
        XF_FeatReq pos_reqs[24];
        size_t np = 0;
        pos_reqs[np++] = (XF_FeatReq){ XF_TAG('a','b','v','m'), MASK_GLOBAL, 0 };
        pos_reqs[np++] = (XF_FeatReq){ XF_TAG('b','l','w','m'), MASK_GLOBAL, 0 };
        pos_reqs[np++] = (XF_FeatReq){ XF_TAG('d','i','s','t'), MASK_GLOBAL, 0 };
        if (!disable_kern) {
            pos_reqs[np++] = (XF_FeatReq){ XF_TAG('k','e','r','n'), MASK_GLOBAL, 0 };
        }
        pos_reqs[np++] = (XF_FeatReq){ XF_TAG('c','u','r','s'), MASK_GLOBAL, 0 };
        pos_reqs[np++] = (XF_FeatReq){ XF_TAG('m','a','r','k'), MASK_GLOBAL, 0 };
        pos_reqs[np++] = (XF_FeatReq){ XF_TAG('m','k','m','k'), MASK_GLOBAL, 0 };
        for (size_t u = 0; u < user_cnt; ++u) pos_reqs[np++] = user_reqs[u];
        uint8_t gpos_id = user_cnt ? 0u : (disable_kern ? OT_STAGE_GPOS_NOKERN : OT_STAGE_GPOS_KERN);
        (void)gpos_run_stage(&buf, gpos_id, script_tag, lang_tag, pos_reqs, np, &has_gpos_kern);
        if (buf.oom) {
            ot_buf_free(&buf);
            return XF_SFNT_ERR_NOMEM;
        }
    }

    if (!disable_kern && !has_gpos_kern && face->info.has_kerning && buf.len > 1u) {
        for (size_t i = 0; i + 1u < buf.len; ++i) {
            if (buf.items[i].zero_advance) continue;
            size_t j = i + 1u;
            while (j < buf.len && buf.items[j].zero_advance) ++j;
            if (j >= buf.len) break;
            int32_t kfu = 0;
            uint32_t left_g  = rtl ? buf.items[j].gid : buf.items[i].gid;
            uint32_t right_g = rtl ? buf.items[i].gid : buf.items[j].gid;
            st = xf_sfnt_kern_pair(face, left_g, right_g, 0, &kfu);
            if (st != XF_SFNT_OK) { ot_buf_free(&buf); return st; }
            if (rtl) buf.items[j].x_adv_fu += kfu;
            else     buf.items[i].x_adv_fu += kfu;
        }
    }

    /* 6. Convert to visual L-to-R order, scale design units to 26.6, and resolve attachments! */
    if (buf.len == 0u) {
        ot_buf_free(&buf);
        return XF_SFNT_OK;
    }

    size_t n = buf.len;
    XF_ShapedGlyph *out = xf_face_alloc(face, n * sizeof(XF_ShapedGlyph));
    if (!out) {
        ot_buf_free(&buf);
        return XF_SFNT_ERR_NOMEM;
    }

    uint16_t upem = face->info.units_per_em;
    bool any_attach = false;
    for (size_t vis = 0; vis < n; ++vis) {
        size_t log_i = rtl ? (n - 1u - vis) : vis;
        const XF_OtGlyph *g = &buf.items[log_i];
        if (g->attach_to >= 0) any_attach = true;
        int32_t xa = g->zero_advance ? 0 : xf_scale_fu_to_26_6(g->x_adv_fu, size_26_6, upem);
        int32_t ya = g->zero_advance ? 0 : xf_scale_fu_to_26_6(g->y_adv_fu, size_26_6, upem);
        int32_t xo = xf_scale_fu_to_26_6(g->x_off_fu, size_26_6, upem);
        int32_t yo = xf_scale_fu_to_26_6(g->y_off_fu, size_26_6, upem);
        out[vis] = (XF_ShapedGlyph){
            .glyph_id = g->gid,
            .cluster = g->cluster,
            .x_advance = xa,
            .y_advance = ya,
            .x_offset = xo,
            .y_offset = yo
        };
    }

    if (any_attach) {
        int32_t stack_pen[64];
        uint8_t stack_res[64];
        int32_t *pen_x = (n <= 64u) ? stack_pen : xf_face_alloc(face, n * sizeof(int32_t));
        uint8_t *resolved = (n <= 64u) ? stack_res : xf_face_alloc(face, n);
        if (!pen_x || !resolved) {
            if (n > 64u) {
                xf_face_free(face, resolved);
                xf_face_free(face, pen_x);
            }
            xf_face_free(face, out);
            ot_buf_free(&buf);
            return XF_SFNT_ERR_NOMEM;
        }
        int32_t cur_pen = 0;
        for (size_t vis = 0; vis < n; ++vis) {
            pen_x[vis] = cur_pen;
            cur_pen += out[vis].x_advance;
        }
        memset(resolved, 0, n);

        /* Resolve mark/cursive attachment chains (topological loop bounded by 8 hops). */
        for (int pass = 0; pass < 8; ++pass) {
            bool progress = false;
            for (size_t log_i = 0; log_i < n; ++log_i) {
                size_t vis_i = rtl ? (n - 1u - log_i) : log_i;
                if (resolved[vis_i]) continue;
                int32_t att_log = buf.items[log_i].attach_to;
                if (att_log < 0 || (size_t)att_log >= n) {
                    resolved[vis_i] = 1u;
                    continue;
                }
                size_t vis_b = rtl ? (n - 1u - (size_t)att_log) : (size_t)att_log;
                if (!resolved[vis_b]) continue;
                int32_t dx = xf_scale_fu_to_26_6(buf.items[log_i].anchor_dx_fu, size_26_6, upem);
                int32_t dy = xf_scale_fu_to_26_6(buf.items[log_i].anchor_dy_fu, size_26_6, upem);
                out[vis_i].x_offset += (pen_x[vis_b] - pen_x[vis_i]) + out[vis_b].x_offset + dx;
                out[vis_i].y_offset += out[vis_b].y_offset + dy;
                resolved[vis_i] = 1u;
                progress = true;
            }
            if (!progress) break;
        }
        if (n > 64u) {
            xf_face_free(face, resolved);
            xf_face_free(face, pen_x);
        }
    }

    ot_buf_free(&buf);
    *out_glyphs = out;
    *out_count = n;
    return XF_SFNT_OK;
}

void xf_sfnt_free_shaped(XF_SfntFace *face, XF_ShapedGlyph *glyphs) {
    if (!face || !glyphs) return;
    xf_face_free(face, glyphs);
}

#endif /* !XFONT_LITE */
