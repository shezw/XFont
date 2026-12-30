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
        uint8_t *colr = NULL, *cpal = NULL;
        uint32_t colr_l = 0, cpal_l = 0;
        XF_SfntStatus s1 = xf_load_table(f, XF_TAG('C','O','L','R'), &colr, &colr_l);
        if (s1 != XF_SFNT_OK && s1 != XF_SFNT_ERR_NOT_FOUND) return s1;
        XF_SfntStatus s2 = xf_load_table(f, XF_TAG('C','P','A','L'), &cpal, &cpal_l);
        if (s2 != XF_SFNT_OK && s2 != XF_SFNT_ERR_NOT_FOUND) {
            xf_face_free(f, colr);
            return s2;
        }
        f->colr_data = colr; f->colr_len = colr_l;
        f->cpal_data = cpal; f->cpal_len = cpal_l;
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
        uint8_t *cblc = NULL;
        uint32_t cblc_l = 0;
        XF_SfntStatus st = xf_load_table(f, XF_TAG('C','B','L','C'), &cblc, &cblc_l);
        if (st != XF_SFNT_OK && st != XF_SFNT_ERR_NOT_FOUND) return st;
        f->cblc_data = cblc; f->cblc_len = cblc_l;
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

    XF_SfntOutline outline = {0};
    XF_SfntStatus st = xf_sfnt_load_outline(face, gid, &outline);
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

    void *pmem = NULL;
    RomanPath *rp = NULL;
    st = build_roman_path(face, &outline, scale, sub_x - (float)ix0, -(float)iy0, &pmem, &rp);
    xf_sfnt_free_outline(face, &outline);
    if (st != XF_SFNT_OK) return st;

    uint8_t *a8 = xf_face_alloc(face, (size_t)w * (size_t)h);
    if (!a8) {
        xf_face_free(face, pmem);
        return XF_SFNT_ERR_NOMEM;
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
