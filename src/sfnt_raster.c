/* XFont | X F O N T | 2026-12-30
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "sfnt_internal.h"
#include "roman.h"
#include <math.h>

static void unit_normal(float dx, float dy, float sign, float *nx, float *ny) {
    float len = hypotf(dx, dy);
    if (len <= 1e-5f) {
        *nx = 0.0f;
        *ny = 0.0f;
    } else {
        *nx = sign * (dy / len);
        *ny = -sign * (dx / len);
    }
}

static void shift_point(float *x, float *y, float n1x, float n1y, float n2x, float n2y,
                        float hx, float hy) {
    float ax = n1x + n2x, ay = n1y + n2y;
    float d = 1.0f + (n1x * n2x + n1y * n2y);
    float sx = 0.0f, sy = 0.0f;
    if (d > 0.25f) {
        sx = ax / d;
        sy = ay / d;
        if (sx < -1.5f) sx = -1.5f;
        if (sx >  1.5f) sx =  1.5f;
        if (sy < -1.5f) sy = -1.5f;
        if (sy >  1.5f) sy =  1.5f;
    } else {
        sx = n2x;
        sy = n2y;
    }
    *x += hx * sx;
    *y += hy * sy;
}

void xf_sfnt_embolden_outline(XF_SfntOutline *outline, float x_strength, float y_strength) {
    if (!outline || outline->count == 0u || (x_strength == 0.0f && y_strength == 0.0f)) return;

    /* Determine dominant outer winding sign in Y-up design space across all contours:
     * TrueType outer contours have signed area < 0 (CW), CFF outer contours > 0 (CCW). */
    float max_abs_area = 0.0f;
    float outer_sign = -1.0f;
    size_t i = 0;
    while (i < outline->count) {
        if (outline->ops[i].verb != XF_PATH_MOVE) { ++i; continue; }
        float sx = outline->ops[i].pts[0], sy = outline->ops[i].pts[1];
        float cx = sx, cy = sy;
        float area = 0.0f;
        ++i;
        while (i < outline->count && outline->ops[i].verb != XF_PATH_MOVE) {
            const XF_OutlineOp *op = &outline->ops[i];
            if (op->verb == XF_PATH_LINE) {
                area += cx * op->pts[1] - op->pts[0] * cy;
                cx = op->pts[0]; cy = op->pts[1];
            } else if (op->verb == XF_PATH_QUAD) {
                area += cx * op->pts[1] - op->pts[0] * cy;
                area += op->pts[0] * op->pts[3] - op->pts[2] * op->pts[1];
                cx = op->pts[2]; cy = op->pts[3];
            } else if (op->verb == XF_PATH_CUBIC) {
                area += cx * op->pts[1] - op->pts[0] * cy;
                area += op->pts[0] * op->pts[3] - op->pts[2] * op->pts[1];
                area += op->pts[2] * op->pts[5] - op->pts[4] * op->pts[3];
                cx = op->pts[4]; cy = op->pts[5];
            } else if (op->verb == XF_PATH_CLOSE) {
                area += cx * sy - sx * cy;
                ++i;
                break;
            }
            ++i;
        }
        if (fabsf(area) > max_abs_area) {
            max_abs_area = fabsf(area);
            outer_sign = (area >= 0.0f) ? 1.0f : -1.0f;
        }
    }

    float hx = 0.5f * x_strength;
    float hy = 0.5f * y_strength;

    i = 0;
    while (i < outline->count) {
        if (outline->ops[i].verb != XF_PATH_MOVE) { ++i; continue; }
        size_t c_move = i++;
        size_t c_end = c_move + 1u;
        while (c_end < outline->count && outline->ops[c_end].verb != XF_PATH_MOVE &&
               outline->ops[c_end].verb != XF_PATH_CLOSE) {
            ++c_end;
        }
        if (c_end > c_move + 1u) {
            float sx = outline->ops[c_move].pts[0], sy = outline->ops[c_move].pts[1];
            /* Find last non-zero tangent entering start vertex and first leaving start vertex. */
            float first_nx = 0.0f, first_ny = 0.0f, last_nx = 0.0f, last_ny = 0.0f;
            bool got_first = false;
            float px = sx, py = sy;
            for (size_t k = c_move + 1u; k < c_end; ++k) {
                const XF_OutlineOp *op = &outline->ops[k];
                int cnt = (op->verb == XF_PATH_LINE) ? 1 : (op->verb == XF_PATH_QUAD) ? 2 : 3;
                for (int p = 0; p < cnt; ++p) {
                    float qx = op->pts[p * 2], qy = op->pts[p * 2 + 1];
                    float nx = 0.0f, ny = 0.0f;
                    unit_normal(qx - px, qy - py, outer_sign, &nx, &ny);
                    if (nx != 0.0f || ny != 0.0f) {
                        if (!got_first) { first_nx = nx; first_ny = ny; got_first = true; }
                        last_nx = nx; last_ny = ny;
                    }
                    px = qx; py = qy;
                }
            }
            float close_nx = 0.0f, close_ny = 0.0f;
            unit_normal(sx - px, sy - py, outer_sign, &close_nx, &close_ny);
            if (close_nx != 0.0f || close_ny != 0.0f) { last_nx = close_nx; last_ny = close_ny; }

            if (got_first) {
                float cur_in_nx = last_nx, cur_in_ny = last_ny;
                px = sx; py = sy;
                shift_point(&outline->ops[c_move].pts[0], &outline->ops[c_move].pts[1],
                            last_nx, last_ny, first_nx, first_ny, hx, hy);

                for (size_t k = c_move + 1u; k < c_end; ++k) {
                    XF_OutlineOp *op = &outline->ops[k];
                    int cnt = (op->verb == XF_PATH_LINE) ? 1 : (op->verb == XF_PATH_QUAD) ? 2 : 3;
                    for (int p = 0; p < cnt; ++p) {
                        float qx = op->pts[p * 2], qy = op->pts[p * 2 + 1];
                        float seg_nx = 0.0f, seg_ny = 0.0f;
                        unit_normal(qx - px, qy - py, outer_sign, &seg_nx, &seg_ny);
                        if (seg_nx != 0.0f || seg_ny != 0.0f) {
                            cur_in_nx = seg_nx; cur_in_ny = seg_ny;
                        }
                        /* Look ahead for next non-zero segment normal. */
                        float next_nx = first_nx, next_ny = first_ny;
                        bool found_next = false;
                        float lx = qx, ly = qy;
                        for (size_t nk = k; nk < c_end && !found_next; ++nk) {
                            const XF_OutlineOp *nop = &outline->ops[nk];
                            int ncnt = (nop->verb == XF_PATH_LINE) ? 1 : (nop->verb == XF_PATH_QUAD) ? 2 : 3;
                            int np_start = (nk == k) ? (p + 1) : 0;
                            for (int np = np_start; np < ncnt; ++np) {
                                float nqx = nop->pts[np * 2], nqy = nop->pts[np * 2 + 1];
                                float nnx = 0.0f, nny = 0.0f;
                                unit_normal(nqx - lx, nqy - ly, outer_sign, &nnx, &nny);
                                if (nnx != 0.0f || nny != 0.0f) {
                                    next_nx = nnx; next_ny = nny;
                                    found_next = true;
                                    break;
                                }
                                lx = nqx; ly = nqy;
                            }
                        }
                        if (!found_next && (close_nx != 0.0f || close_ny != 0.0f)) {
                            float nnx = 0.0f, nny = 0.0f;
                            unit_normal(sx - qx, sy - qy, outer_sign, &nnx, &nny);
                            if (nnx != 0.0f || nny != 0.0f) { next_nx = nnx; next_ny = nny; }
                        }
                        shift_point(&op->pts[p * 2], &op->pts[p * 2 + 1],
                                    cur_in_nx, cur_in_ny, next_nx, next_ny, hx, hy);
                        px = qx; py = qy;
                    }
                }
            }
        }
        i = (c_end < outline->count && outline->ops[c_end].verb == XF_PATH_CLOSE) ? (c_end + 1u) : c_end;
    }
    xf_outline_compute_bounds(outline);
}

static XF_SfntStatus build_roman_path(XF_SfntFace *face, const XF_SfntOutline *o,
                                      float scale, float tx, float ty,
                                      void **out_mem, RomanPath **out_rp) {
    enum { ROMAN_MAX_EDGES = 8192u };
    size_t cap = o->count * 4u + 32u;
    if (cap < 128u) cap = 128u;
    if (cap > ROMAN_MAX_EDGES) cap = ROMAN_MAX_EDGES;

    for (int pass = 0; pass < 2; ++pass) {
        size_t bytes = roman_path_bytes(cap, 0u);
        if (!bytes) return XF_SFNT_ERR_LIMIT;
        void *mem = xf_face_alloc(face, bytes);
        if (!mem) return XF_SFNT_ERR_NOMEM;
        RomanPath *rp = roman_path_begin(mem, cap, 0u);
        if (!rp) { xf_face_free(face, mem); return XF_SFNT_ERR_LIMIT; }

        for (size_t i = 0; i < o->count; ++i) {
            const XF_OutlineOp *op = &o->ops[i];
            switch ((XF_PathVerb)op->verb) {
                case XF_PATH_MOVE:
                    roman_move(rp, op->pts[0] * scale + tx, -op->pts[1] * scale + ty);
                    break;
                case XF_PATH_LINE:
                    roman_line(rp, op->pts[0] * scale + tx, -op->pts[1] * scale + ty);
                    break;
                case XF_PATH_QUAD:
                    roman_quad(rp,
                               op->pts[0] * scale + tx, -op->pts[1] * scale + ty,
                               op->pts[2] * scale + tx, -op->pts[3] * scale + ty);
                    break;
                case XF_PATH_CUBIC: {
                    float c[6] = {
                        op->pts[0] * scale + tx, -op->pts[1] * scale + ty,
                        op->pts[2] * scale + tx, -op->pts[3] * scale + ty,
                        op->pts[4] * scale + tx, -op->pts[5] * scale + ty
                    };
                    roman_cubic(rp, c);
                    break;
                }
                case XF_PATH_CLOSE:
                    roman_close(rp);
                    break;
            }
        }
        size_t needed = roman_finish(rp);
        if (needed == SIZE_MAX) {
            xf_face_free(face, mem);
            return XF_SFNT_ERR_LIMIT;
        }
        if (needed <= cap) {
            *out_mem = mem;
            *out_rp = rp;
            return XF_SFNT_OK;
        }
        xf_face_free(face, mem);
        if (needed > ROMAN_MAX_EDGES) return XF_SFNT_ERR_LIMIT;
        cap = needed;
    }
    return XF_SFNT_ERR_LIMIT;
}

/* --- COLRv0 + CPAL Multi-Layer Color Glyph Rendering via Roman --- */
static XF_SfntStatus try_render_colrv0(XF_SfntFace *f, uint32_t gid, int32_t size_26_6,
                                       int32_t embolden_x_26_6, int32_t subpixel_x_26_6,
                                       XF_SfntBitmap *out, bool *out_matched) {
    *out_matched = false;
    if (!f->colr_ready) {
        const uint8_t *colr = NULL, *cpal = NULL;
        uint32_t colr_l = 0, cpal_l = 0;
        bool colr_own = false, cpal_own = false;
        XF_SfntStatus s1 = xf_load_table_view(f, XF_TAG('C','O','L','R'), &colr, &colr_l, &colr_own);
        if (s1 != XF_SFNT_OK && s1 != XF_SFNT_ERR_NOT_FOUND) return s1;
        XF_SfntStatus s2 = xf_load_table_view(f, XF_TAG('C','P','A','L'), &cpal, &cpal_l, &cpal_own);
        if (s2 != XF_SFNT_OK && s2 != XF_SFNT_ERR_NOT_FOUND) {
            if (colr_own) xf_face_free(f, (void *)colr);
            return s2;
        }
        f->colr_data = colr; f->colr_len = colr_l;
        f->cpal_data = cpal; f->cpal_len = cpal_l;
        if (colr_own) f->owned_tables |= XF_TBL_OWN_COLR;
        if (cpal_own) f->owned_tables |= XF_TBL_OWN_CPAL;
        f->colr_ready = true;
    }
    if (!f->colr_data || f->colr_len < 14u || !f->cpal_data || f->cpal_len < 14u) {
        return XF_SFNT_OK;
    }
    uint16_t num_base = read16(f->colr_data + 2);
    uint32_t base_off = read32(f->colr_data + 4);
    uint32_t lay_off  = read32(f->colr_data + 8);
    uint16_t num_lay  = read16(f->colr_data + 12);
    if (!num_base || (uint64_t)base_off + (uint64_t)num_base * 6u > f->colr_len ||
        (uint64_t)lay_off + (uint64_t)num_lay * 4u > f->colr_len) {
        return XF_SFNT_OK;
    }

    /* Binary search BaseGlyphRecord { uint16 gid, uint16 firstLayer, uint16 numLayers }. */
    uint16_t lo = 0, hi = num_base;
    int found = -1;
    while (lo < hi) {
        uint16_t mid = (uint16_t)(lo + (hi - lo) / 2u);
        uint16_t bg = read16(f->colr_data + base_off + (size_t)mid * 6u);
        if (gid < bg) hi = mid;
        else if (gid > bg) lo = (uint16_t)(mid + 1u);
        else { found = (int)mid; break; }
    }
    if (found < 0) return XF_SFNT_OK;

    uint16_t first_layer = read16(f->colr_data + base_off + (size_t)found * 6u + 2u);
    uint16_t layer_cnt   = read16(f->colr_data + base_off + (size_t)found * 6u + 4u);
    if (!layer_cnt || (uint32_t)first_layer + layer_cnt > num_lay) return XF_SFNT_OK;

    uint16_t num_entries = read16(f->cpal_data + 2);
    uint16_t num_pals    = read16(f->cpal_data + 4);
    uint16_t num_crecs   = read16(f->cpal_data + 6);
    uint32_t crecs_off   = read32(f->cpal_data + 8);
    if (!num_pals || (uint64_t)crecs_off + (uint64_t)num_crecs * 4u > f->cpal_len) return XF_SFNT_OK;
    uint16_t pal0_base = read16(f->cpal_data + 12);

    *out_matched = true;
    float scale = (float)size_26_6 / (64.0f * (float)f->info.units_per_em);
    float sub_x = (float)subpixel_x_26_6 / 64.0f;
    float emb_fu = (embolden_x_26_6 > 0 && scale > 0.0f) ? (((float)embolden_x_26_6 / 64.0f) / scale) : 0.0f;

    /* Pass 1: union pixel bounds across layers. */
    bool have_box = false;
    float d_xmin = 0.0f, d_ymin = 0.0f, d_xmax = 0.0f, d_ymax = 0.0f;
    for (uint16_t li = 0; li < layer_cnt; ++li) {
        uint16_t lgid = read16(f->colr_data + lay_off + (size_t)(first_layer + li) * 4u);
        XF_SfntOutline o = {0};
        XF_SfntStatus st = xf_sfnt_load_outline(f, lgid, &o);
        if (st != XF_SFNT_OK) return st;
        if (emb_fu > 0.0f) xf_sfnt_embolden_outline(&o, emb_fu, 0.0f);
        if (o.has_bounds) {
            float x0 = o.xmin * scale + sub_x, x1 = o.xmax * scale + sub_x;
            float y0 = -o.ymax * scale,        y1 = -o.ymin * scale;
            if (!have_box) { d_xmin = x0; d_xmax = x1; d_ymin = y0; d_ymax = y1; have_box = true; }
            else {
                if (x0 < d_xmin) d_xmin = x0;
                if (x1 > d_xmax) d_xmax = x1;
                if (y0 < d_ymin) d_ymin = y0;
                if (y1 > d_ymax) d_ymax = y1;
            }
        }
        xf_sfnt_free_outline(f, &o);
    }
    if (!have_box) return XF_SFNT_OK;

    int32_t ix0 = (int32_t)floorf(d_xmin), iy0 = (int32_t)floorf(d_ymin);
    int32_t ix1 = (int32_t)ceilf(d_xmax),  iy1 = (int32_t)ceilf(d_ymax);
    int32_t w = ix1 - ix0, h = iy1 - iy0;
    if (w <= 0 || h <= 0) return XF_SFNT_OK;
    if (w > 4096 || h > 4096) return XF_SFNT_ERR_LIMIT;

    size_t px_bytes = (size_t)w * (size_t)h * 4u;
    uint32_t *argb = xf_face_alloc(f, px_bytes);
    if (!argb) return XF_SFNT_ERR_NOMEM;
    memset(argb, 0, px_bytes);

    RomanTarget dst = { .pixels = argb, .width = w, .height = h, .stride = w };
    RomanWindow clip = { 0.0f, 0.0f, (float)w, (float)h };

    for (uint16_t li = 0; li < layer_cnt; ++li) {
        uint16_t lgid = read16(f->colr_data + lay_off + (size_t)(first_layer + li) * 4u);
        uint16_t pidx = read16(f->colr_data + lay_off + (size_t)(first_layer + li) * 4u + 2u);
        uint32_t straight_argb = 0xFFFFFFFFu;
        if (pidx != 0xFFFFu) {
            if (pidx >= num_entries || (uint32_t)pal0_base + pidx >= num_crecs) continue;
            const uint8_t *cr = f->cpal_data + crecs_off + (size_t)(pal0_base + pidx) * 4u;
            straight_argb = ((uint32_t)cr[3] << 24) | ((uint32_t)cr[2] << 16) |
                            ((uint32_t)cr[1] << 8) | cr[0];
        }
        XF_SfntOutline o = {0};
        XF_SfntStatus st = xf_sfnt_load_outline(f, lgid, &o);
        if (st != XF_SFNT_OK) { xf_face_free(f, argb); return st; }
        if (emb_fu > 0.0f) xf_sfnt_embolden_outline(&o, emb_fu, 0.0f);
        if (o.count > 0u) {
            void *pmem = NULL;
            RomanPath *rp = NULL;
            st = build_roman_path(f, &o, scale, sub_x - (float)ix0, -(float)iy0, &pmem, &rp);
            if (st == XF_SFNT_OK) {
                RomanBrush brush = { .color = straight_argb };
                roman_draw_path(dst, clip, rp, 0, 0, brush, false, 0.0f, false);
                xf_face_free(f, pmem);
            }
        }
        xf_sfnt_free_outline(f, &o);
    }

    *out = (XF_SfntBitmap){
        .pixels = (uint8_t *)argb,
        .width = (uint32_t)w,
        .height = (uint32_t)h,
        .stride = w * 4,
        .left = ix0,
        .top = -iy0,
        .is_bgra = true
    };
    return XF_SFNT_OK;
}

/* --- CBDT + CBLC Embedded PNG Color Bitmap Rendering via Roman --- */
static XF_SfntStatus try_render_cbdt(XF_SfntFace *f, uint32_t gid, int32_t size_26_6,
                                     XF_SfntBitmap *out, bool *out_matched) {
    *out_matched = false;
    if (!f->decompress.png_decode_argb32) return XF_SFNT_OK;
    const XF_SfntTableEntry *cbdt_e = xf_find_table(f, XF_TAG('C','B','D','T'));
    if (!cbdt_e) return XF_SFNT_OK;

    if (!f->cblc_ready) {
        const uint8_t *cblc = NULL;
        uint32_t cblc_l = 0;
        bool cblc_own = false;
        XF_SfntStatus st = xf_load_table_view(f, XF_TAG('C','B','L','C'), &cblc, &cblc_l, &cblc_own);
        if (st != XF_SFNT_OK && st != XF_SFNT_ERR_NOT_FOUND) return st;
        f->cblc_data = cblc; f->cblc_len = cblc_l;
        if (cblc_own) f->owned_tables |= XF_TBL_OWN_CBLC;
        f->cblc_ready = true;
    }
    if (!f->cblc_data || f->cblc_len < 8u) return XF_SFNT_OK;

    uint32_t num_sizes = read32(f->cblc_data + 4);
    if (!num_sizes || 8u + (uint64_t)num_sizes * 48u > f->cblc_len) return XF_SFNT_OK;

    int32_t target_ppem = (size_26_6 + 32) / 64;
    if (target_ppem < 1) target_ppem = 1;

    const uint8_t *best_bs = NULL;
    int32_t best_ppem = 0;
    for (uint32_t s = 0; s < num_sizes; ++s) {
        const uint8_t *bs = f->cblc_data + 8u + (size_t)s * 48u;
        uint16_t start_g = read16(bs + 40);
        uint16_t end_g   = read16(bs + 42);
        uint8_t ppem_y   = bs[45];
        if (gid < start_g || gid > end_g || ppem_y == 0u) continue;
        if (!best_bs ||
            (best_ppem < target_ppem && ppem_y > best_ppem) ||
            (ppem_y >= target_ppem && best_ppem >= target_ppem && ppem_y < best_ppem)) {
            best_bs = bs;
            best_ppem = ppem_y;
        }
    }
    if (!best_bs) return XF_SFNT_OK;

    uint32_t sub_arr_off = read32(best_bs);
    uint32_t sub_cnt     = read32(best_bs + 8);
    if ((uint64_t)sub_arr_off + (uint64_t)sub_cnt * 8u > f->cblc_len) return XF_SFNT_OK;

    for (uint32_t si = 0; si < sub_cnt; ++si) {
        const uint8_t *ar = f->cblc_data + sub_arr_off + (size_t)si * 8u;
        uint16_t fg = read16(ar), lg = read16(ar + 2);
        uint32_t rel_off = read32(ar + 4);
        if (gid < fg || gid > lg) continue;
        uint64_t st_pos = (uint64_t)sub_arr_off + rel_off;
        if (st_pos + 8u > f->cblc_len) break;
        const uint8_t *ist = f->cblc_data + (size_t)st_pos;
        uint16_t idx_fmt = read16(ist);
        uint16_t img_fmt = read16(ist + 2);
        uint32_t img_base = read32(ist + 4);
        if (img_fmt != 17u && img_fmt != 18u && img_fmt != 19u) continue;

        uint32_t g_off = 0, g_next = 0;
        uint32_t local = gid - fg;
        if (idx_fmt == 1u) {
            if (st_pos + 8u + (uint64_t)(local + 2u) * 4u > f->cblc_len) break;
            g_off  = img_base + read32(ist + 8u + local * 4u);
            g_next = img_base + read32(ist + 8u + (local + 1u) * 4u);
        } else if (idx_fmt == 3u) {
            if (st_pos + 8u + (uint64_t)(local + 2u) * 2u > f->cblc_len) break;
            g_off  = img_base + read16(ist + 8u + local * 2u);
            g_next = img_base + read16(ist + 8u + (local + 1u) * 2u);
        } else if (idx_fmt == 2u) {
            if (st_pos + 12u > f->cblc_len) break;
            uint32_t isz = read32(ist + 8u);
            g_off = img_base + local * isz;
            g_next = g_off + isz;
        } else {
            continue;
        }
        if (g_next <= g_off || g_next > cbdt_e->length) continue;

        uint32_t rec_len = g_next - g_off;
        uint8_t *rec = xf_face_alloc(f, rec_len);
        if (!rec) return XF_SFNT_ERR_NOMEM;
        XF_SfntStatus st = xf_read_exact(f, (uint64_t)cbdt_e->offset + g_off, rec, rec_len);
        if (st != XF_SFNT_OK) { xf_face_free(f, rec); return st; }

        int8_t bx = 0, by = 0;
        uint32_t png_off = 0, png_len = 0;
        if (img_fmt == 17u && rec_len >= 9u) {
            bx = (int8_t)rec[2]; by = (int8_t)rec[3];
            png_len = read32(rec + 5); png_off = 9u;
        } else if (img_fmt == 18u && rec_len >= 12u) {
            bx = (int8_t)rec[2]; by = (int8_t)rec[3];
            png_len = read32(rec + 8); png_off = 12u;
        } else if (img_fmt == 19u && rec_len >= 4u) {
            bx = (int8_t)best_bs[16]; by = (int8_t)best_bs[17];
            png_len = read32(rec); png_off = 4u;
        }
        if (!png_len || png_off + png_len > rec_len) {
            xf_face_free(f, rec);
            continue;
        }

        uint32_t *png_px = NULL;
        uint32_t pw = 0, ph = 0;
        st = f->decompress.png_decode_argb32(f->decompress.user, rec + png_off, png_len,
                                             &png_px, &pw, &ph);
        xf_face_free(f, rec);
        if (st != XF_SFNT_OK || !png_px || !pw || !ph) {
            xf_face_free(f, png_px);
            return st;
        }

        *out_matched = true;
        float ratio = (float)size_26_6 / (64.0f * (float)best_ppem);
        int32_t dw = (int32_t)lroundf((float)pw * ratio);
        int32_t dh = (int32_t)lroundf((float)ph * ratio);
        if (dw < 1) dw = 1;
        if (dh < 1) dh = 1;
        int32_t dleft = (int32_t)lroundf((float)bx * ratio);
        int32_t dtop  = (int32_t)lroundf((float)by * ratio);

        if ((uint32_t)dw == pw && (uint32_t)dh == ph) {
            *out = (XF_SfntBitmap){
                .pixels = (uint8_t *)png_px,
                .width = pw, .height = ph, .stride = (int32_t)(pw * 4u),
                .left = dleft, .top = dtop, .is_bgra = true
            };
            return XF_SFNT_OK;
        }

        uint32_t *scaled = xf_face_alloc(f, (size_t)dw * (size_t)dh * 4u);
        if (!scaled) { xf_face_free(f, png_px); return XF_SFNT_ERR_NOMEM; }
        memset(scaled, 0, (size_t)dw * (size_t)dh * 4u);
        RomanTarget dst = { .pixels = scaled, .width = dw, .height = dh, .stride = dw };
        RomanTarget src = { .pixels = png_px, .width = (int32_t)pw, .height = (int32_t)ph, .stride = (int32_t)pw };
        RomanWindow win = { 0.0f, 0.0f, (float)dw, (float)dh };
        if (dw < (int32_t)pw) roman_draw_image_area(dst, win, src, win, 255u);
        else roman_draw_image(dst, win, src, win, 255u, false);
        xf_face_free(f, png_px);

        *out = (XF_SfntBitmap){
            .pixels = (uint8_t *)scaled,
            .width = (uint32_t)dw, .height = (uint32_t)dh, .stride = dw * 4,
            .left = dleft, .top = dtop, .is_bgra = true
        };
        return XF_SFNT_OK;
    }
    return XF_SFNT_OK;
}

/* --- Direct Analytical A8 Scanline Rasterizer (zero edge-list / zero ARGB32) --- */
enum { XF_DIRECT_A8_MAX_CELLS = 4096 };

static void raster_a8_line(float *acc, int32_t w, int32_t h,
                           float x0, float y0, float x1, float y1) {
    float dir = 1.0f;
    if (y0 == y1) return;
    if (y0 > y1) {
        float tx = x0; x0 = x1; x1 = tx;
        float ty = y0; y0 = y1; y1 = ty;
        dir = -1.0f;
    }
    if (y1 <= 0.0f || y0 >= (float)h) return;

    float inv_dy = (x1 - x0) / (y1 - y0);
    if (y0 < 0.0f) {
        x0 += (0.0f - y0) * inv_dy;
        y0 = 0.0f;
    }
    if (y1 > (float)h) {
        x1 += ((float)h - y1) * inv_dy;
        y1 = (float)h;
    }
    if (y1 <= y0) return;

    int32_t stride = w + 1;
    int32_t iy = (int32_t)floorf(y0);
    if (iy < 0) iy = 0;
    float fw = (float)w;

    while (iy < h && (float)iy < y1) {
        float ry0 = (y0 > (float)iy) ? y0 : (float)iy;
        float ry1 = (y1 < (float)(iy + 1)) ? y1 : (float)(iy + 1);
        float seg_h = ry1 - ry0;
        if (seg_h > 0.0f) {
            float rx0 = x0 + (ry0 - y0) * inv_dy;
            float rx1 = x0 + (ry1 - y0) * inv_dy;
            float sdy = dir * seg_h;
            float xl = (rx0 < rx1) ? rx0 : rx1;
            float xr = (rx0 < rx1) ? rx1 : rx0;
            float *row = acc + (size_t)iy * (size_t)stride;

            if (xr <= 0.0f) {
                row[0] += sdy;
            } else if (xl < fw) {
                int32_t ix0 = (xl > 0.0f) ? (int32_t)floorf(xl) : 0;
                int32_t ix1 = (xr < fw) ? (int32_t)floorf(xr) : w;
                if (xl >= 0.0f && xr <= fw && (ix0 == ix1 || (xr == (float)(ix0 + 1) && ix0 < w))) {
                    if (ix0 >= w) ix0 = w - 1;
                    float xm = 0.5f * (xl + xr) - (float)ix0;
                    row[ix0]     += sdy * (1.0f - xm);
                    row[ix0 + 1] += sdy * xm;
                } else {
                    float dx = xr - xl;
                    float dy_dx = (dx > 0.0f) ? (sdy / dx) : 0.0f;
                    if (xl < 0.0f) {
                        row[0] += (0.0f - xl) * dy_dx;
                        xl = 0.0f;
                    }
                    if (xr > fw) xr = fw;
                    int32_t ix = (int32_t)floorf(xl);
                    if (ix < 0) ix = 0;
                    while (ix < w && (float)ix < xr) {
                        float cx0 = (xl > (float)ix) ? xl : (float)ix;
                        float cx1 = (xr < (float)(ix + 1)) ? xr : (float)(ix + 1);
                        float cw = cx1 - cx0;
                        if (cw <= 0.0f) break;
                        float sub_dy = cw * dy_dx;
                        float xm = 0.5f * (cx0 + cx1) - (float)ix;
                        row[ix]     += sub_dy * (1.0f - xm);
                        row[ix + 1] += sub_dy * xm;
                        ++ix;
                    }
                }
            }
        }
        ++iy;
    }
}

static void raster_a8_quad(float *acc, int32_t w, int32_t h,
                           float x0, float y0, float x1, float y1, float x2, float y2) {
    float ddx = x0 - 2.0f * x1 + x2;
    float ddy = y0 - 2.0f * y1 + y2;
    float d2 = ddx * ddx + ddy * ddy;
    /* 0.125 px flatness tolerance: n = ceil((d2)^0.25) with branch fast-paths (no sqrtf). */
    if (d2 <= 0.25f) {
        raster_a8_line(acc, w, h, x0, y0, x2, y2);
        return;
    }
    if (d2 <= 16.0f) {
        float mx = 0.25f * (x0 + x2) + 0.5f * x1;
        float my = 0.25f * (y0 + y2) + 0.5f * y1;
        raster_a8_line(acc, w, h, x0, y0, mx, my);
        raster_a8_line(acc, w, h, mx, my, x2, y2);
        return;
    }
    int n;
    if (d2 <= 81.0f) n = 3;
    else if (d2 <= 256.0f) n = 4;
    else {
        n = (int)ceilf(sqrtf(sqrtf(d2)));
        if (n < 5) n = 5;
        if (n > 32) n = 32;
    }
    float dt = 1.0f / (float)n;
    float dx1 = 2.0f * (x1 - x0) * dt + ddx * dt * dt;
    float dy1 = 2.0f * (y1 - y0) * dt + ddy * dt * dt;
    float ddx2 = 2.0f * ddx * dt * dt;
    float ddy2 = 2.0f * ddy * dt * dt;
    float px = x0, py = y0;
    for (int i = 1; i < n; ++i) {
        float nx = px + dx1;
        float ny = py + dy1;
        dx1 += ddx2;
        dy1 += ddy2;
        raster_a8_line(acc, w, h, px, py, nx, ny);
        px = nx; py = ny;
    }
    raster_a8_line(acc, w, h, px, py, x2, y2);
}

static void raster_a8_cubic(float *acc, int32_t w, int32_t h,
                            float x0, float y0, float x1, float y1,
                            float x2, float y2, float x3, float y3) {
    float ax = x0 - 2.0f * x1 + x2, ay = y0 - 2.0f * y1 + y2;
    float bx = x1 - 2.0f * x2 + x3, by = y1 - 2.0f * y2 + y3;
    float m2 = fmaxf(ax * ax + ay * ay, bx * bx + by * by);
    /* Wang's formula for cubic flatness <= 0.125 px: n = ceil(sqrt(6 * sqrt(m2))). */
    if (m2 <= 0.04f) {
        raster_a8_line(acc, w, h, x0, y0, x3, y3);
        return;
    }
    if (m2 <= 0.4444f) {
        float mx = 0.125f * (x0 + 3.0f * (x1 + x2) + x3);
        float my = 0.125f * (y0 + 3.0f * (y1 + y2) + y3);
        raster_a8_line(acc, w, h, x0, y0, mx, my);
        raster_a8_line(acc, w, h, mx, my, x3, y3);
        return;
    }
    int n;
    if (m2 <= 2.25f) n = 3;
    else if (m2 <= 7.11f) n = 4;
    else {
        n = (int)ceilf(sqrtf(6.0f * sqrtf(m2)));
        if (n < 5) n = 5;
        if (n > 48) n = 48;
    }
    float dt = 1.0f / (float)n;
    float px = x0, py = y0;
    for (int i = 1; i < n; ++i) {
        float t = dt * (float)i;
        float mt = 1.0f - t;
        float mt2 = mt * mt, t2 = t * t;
        float nx = mt2 * mt * x0 + 3.0f * mt2 * t * x1 + 3.0f * mt * t2 * x2 + t2 * t * x3;
        float ny = mt2 * mt * y0 + 3.0f * mt2 * t * y1 + 3.0f * mt * t2 * y2 + t2 * t * y3;
        raster_a8_line(acc, w, h, px, py, nx, ny);
        px = nx; py = ny;
    }
    raster_a8_line(acc, w, h, px, py, x3, y3);
}

static void raster_outline_direct_a8(const XF_SfntOutline *o, float scale,
                                     float tx, float ty, int32_t w, int32_t h,
                                     float *acc, uint8_t *a8) {
    size_t cells = (size_t)(w + 1) * (size_t)h;
    memset(acc, 0, cells * sizeof(float));

    float sx = 0.0f, sy = 0.0f, cx = 0.0f, cy = 0.0f;
    bool open = false;
    for (size_t i = 0; i < o->count; ++i) {
        const XF_OutlineOp *op = &o->ops[i];
        switch ((XF_PathVerb)op->verb) {
            case XF_PATH_MOVE:
                if (open && (cx != sx || cy != sy)) {
                    raster_a8_line(acc, w, h, cx, cy, sx, sy);
                }
                sx = cx = op->pts[0] * scale + tx;
                sy = cy = -op->pts[1] * scale + ty;
                open = true;
                break;
            case XF_PATH_LINE: {
                float nx = op->pts[0] * scale + tx;
                float ny = -op->pts[1] * scale + ty;
                raster_a8_line(acc, w, h, cx, cy, nx, ny);
                cx = nx; cy = ny;
                break;
            }
            case XF_PATH_QUAD: {
                float qx = op->pts[0] * scale + tx;
                float qy = -op->pts[1] * scale + ty;
                float nx = op->pts[2] * scale + tx;
                float ny = -op->pts[3] * scale + ty;
                raster_a8_quad(acc, w, h, cx, cy, qx, qy, nx, ny);
                cx = nx; cy = ny;
                break;
            }
            case XF_PATH_CUBIC: {
                float c1x = op->pts[0] * scale + tx;
                float c1y = -op->pts[1] * scale + ty;
                float c2x = op->pts[2] * scale + tx;
                float c2y = -op->pts[3] * scale + ty;
                float nx  = op->pts[4] * scale + tx;
                float ny  = -op->pts[5] * scale + ty;
                raster_a8_cubic(acc, w, h, cx, cy, c1x, c1y, c2x, c2y, nx, ny);
                cx = nx; cy = ny;
                break;
            }
            case XF_PATH_CLOSE:
                if (open && (cx != sx || cy != sy)) {
                    raster_a8_line(acc, w, h, cx, cy, sx, sy);
                }
                cx = sx; cy = sy;
                open = false;
                break;
        }
    }
    if (open && (cx != sx || cy != sy)) {
        raster_a8_line(acc, w, h, cx, cy, sx, sy);
    }

    int32_t stride = w + 1;
    for (int32_t y = 0; y < h; ++y) {
        const float *src = acc + (size_t)y * (size_t)stride;
        uint8_t *dst = a8 + (size_t)y * (size_t)w;
        float winding = 0.0f;
        for (int32_t x = 0; x < w; ++x) {
            winding += src[x];
            float v = fabsf(winding);
            if (v >= 1.0f) {
                dst[x] = 255u;
            } else if (v <= 0.0f) {
                dst[x] = 0u;
            } else {
                dst[x] = (uint8_t)(v * 255.0f + 0.5f);
            }
        }
    }
}

XF_SfntStatus xf_sfnt_render_glyph(XF_SfntFace *face, uint32_t gid, int32_t size_26_6,
                                   int32_t embolden_x_26_6, int32_t subpixel_x_26_6,
                                   bool allow_color, XF_SfntBitmap *out) {
    if (out) *out = (XF_SfntBitmap){0};
    if (!face || !out || gid >= face->info.num_glyphs || size_26_6 < 0) {
        return XF_SFNT_ERR_INVALID;
    }
    if (size_26_6 == 0 || !face->info.units_per_em) return XF_SFNT_OK;

    if (allow_color && face->info.has_color) {
        bool matched = false;
        XF_SfntStatus cst = try_render_colrv0(face, gid, size_26_6, embolden_x_26_6,
                                              subpixel_x_26_6, out, &matched);
        if (cst != XF_SFNT_OK || matched) return cst;
        cst = try_render_cbdt(face, gid, size_26_6, out, &matched);
        if (cst != XF_SFNT_OK || matched) return cst;
    }

    XF_OutlineOp stack_ops[128];
    XF_SfntOutline outline = {
        .ops = stack_ops,
        .count = 0u,
        .capacity = 128u | XF_OUTLINE_STACK_BIT
    };
    XF_SfntStatus st = xf_sfnt_load_outline_into(face, gid, &outline);
    if (st != XF_SFNT_OK) return st;
    if (outline.count == 0u || !outline.has_bounds) {
        xf_sfnt_free_outline(face, &outline);
        return XF_SFNT_OK;
    }

    float scale = (float)size_26_6 / (64.0f * (float)face->info.units_per_em);
    if (embolden_x_26_6 > 0 && scale > 0.0f) {
        float emb_fu = ((float)embolden_x_26_6 / 64.0f) / scale;
        xf_sfnt_embolden_outline(&outline, emb_fu, 0.0f);
    }

    float sub_x = (float)subpixel_x_26_6 / 64.0f;
    float d_xmin = outline.xmin * scale + sub_x;
    float d_xmax = outline.xmax * scale + sub_x;
    float d_ymin = -outline.ymax * scale;
    float d_ymax = -outline.ymin * scale;

    if (!isfinite(d_xmin) || !isfinite(d_xmax) || !isfinite(d_ymin) || !isfinite(d_ymax)) {
        xf_sfnt_free_outline(face, &outline);
        return XF_SFNT_ERR_LIMIT;
    }

    int32_t ix0 = (int32_t)floorf(d_xmin);
    int32_t iy0 = (int32_t)floorf(d_ymin);
    int32_t ix1 = (int32_t)ceilf(d_xmax);
    int32_t iy1 = (int32_t)ceilf(d_ymax);
    int32_t w = ix1 - ix0;
    int32_t h = iy1 - iy0;
    if (w <= 0 || h <= 0) {
        xf_sfnt_free_outline(face, &outline);
        return XF_SFNT_OK;
    }
    if (w > 16384 || h > 16384 || (size_t)w > SIZE_MAX / (size_t)h) {
        xf_sfnt_free_outline(face, &outline);
        return XF_SFNT_ERR_LIMIT;
    }

    uint8_t *a8 = xf_face_alloc(face, (size_t)w * (size_t)h);
    if (!a8) {
        xf_sfnt_free_outline(face, &outline);
        return XF_SFNT_ERR_NOMEM;
    }

    /* Fast path: direct analytical A8 scanline rasterizer (zero heap scratch, zero ARGB32). */
    if ((size_t)(w + 1) * (size_t)h <= (size_t)XF_DIRECT_A8_MAX_CELLS) {
        float acc[XF_DIRECT_A8_MAX_CELLS];
        raster_outline_direct_a8(&outline, scale, sub_x - (float)ix0, -(float)iy0, w, h, acc, a8);
        xf_sfnt_free_outline(face, &outline);
        *out = (XF_SfntBitmap){
            .pixels = a8,
            .width = (uint32_t)w,
            .height = (uint32_t)h,
            .stride = w,
            .left = ix0,
            .top = -iy0,
            .is_bgra = false
        };
        return XF_SFNT_OK;
    }

    /* Large glyph fallback (> 4096 cells, e.g. > 64x64 px): Roman strip rasterizer. */
    void *pmem = NULL;
    RomanPath *rp = NULL;
    st = build_roman_path(face, &outline, scale, sub_x - (float)ix0, -(float)iy0, &pmem, &rp);
    xf_sfnt_free_outline(face, &outline);
    if (st != XF_SFNT_OK) {
        xf_face_free(face, a8);
        return st;
    }

    /* Render in cache-hot 256x8 ARGB32 stack strips and extract A8 coverage. */
    enum { TILE_W = 256, TILE_H = 8 };
    uint32_t strip[TILE_W * TILE_H];
    RomanBrush brush = { .color = 0xFFFFFFFFu, .dst_empty = true };

    for (int32_t ty = 0; ty < h; ty += TILE_H) {
        int32_t th = (h - ty < TILE_H) ? (h - ty) : TILE_H;
        for (int32_t tx = 0; tx < w; tx += TILE_W) {
            int32_t tw = (w - tx < TILE_W) ? (w - tx) : TILE_W;
            memset(strip, 0, (size_t)tw * (size_t)th * sizeof(uint32_t));
            RomanTarget dst = { .pixels = strip, .width = tw, .height = th, .stride = tw };
            RomanWindow clip = { 0.0f, 0.0f, (float)tw, (float)th };
            roman_draw_path(dst, clip, rp, tx, ty, brush, false, 0.0f, false);
            for (int32_t r = 0; r < th; ++r) {
                roman_extract_alpha(strip + (size_t)r * (size_t)tw,
                                    a8 + (size_t)(ty + r) * (size_t)w + (size_t)tx,
                                    (size_t)tw);
            }
        }
    }

    xf_face_free(face, pmem);
    *out = (XF_SfntBitmap){
        .pixels = a8,
        .width = (uint32_t)w,
        .height = (uint32_t)h,
        .stride = w,
        .left = ix0,
        .top = -iy0,
        .is_bgra = false
    };
    return XF_SFNT_OK;
}

void xf_sfnt_free_bitmap(XF_SfntFace *face, XF_SfntBitmap *bitmap) {
    if (!face || !bitmap) return;
    xf_face_free(face, bitmap->pixels);
    *bitmap = (XF_SfntBitmap){0};
}
