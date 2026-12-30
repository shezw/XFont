/* XFont | X F O N T | 2026-12-30
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "sfnt_internal.h"
#include <math.h>

enum {
    TT_ON_CURVE      = 0x01u,
    TT_X_SHORT       = 0x02u,
    TT_Y_SHORT       = 0x04u,
    TT_REPEAT        = 0x08u,
    TT_X_SAME_OR_POS = 0x10u,
    TT_Y_SAME_OR_POS = 0x20u,

    COMP_ARGS_WORDS          = 0x0001u,
    COMP_ARGS_XY             = 0x0002u,
    COMP_HAVE_SCALE          = 0x0008u,
    COMP_MORE_COMPONENTS     = 0x0020u,
    COMP_HAVE_XY_SCALE       = 0x0040u,
    COMP_HAVE_2X2            = 0x0080u,
    COMP_SCALED_OFFSET       = 0x0800u,
    COMP_UNSCALED_OFFSET     = 0x1000u,

    GVAR_EMBEDDED_PEAK       = 0x8000u,
    GVAR_INTERMEDIATE_REGION = 0x4000u,
    GVAR_PRIVATE_POINTS      = 0x2000u,
    GVAR_TUPLE_INDEX_MASK    = 0x0FFFu
};

static XF_SfntStatus glyf_span(XF_SfntFace *f, uint32_t gid,
                               uint32_t *out_glyf_base, uint32_t *out_off, uint32_t *out_len) {
    if (gid >= f->info.num_glyphs) return XF_SFNT_ERR_INVALID;
    const XF_SfntTableEntry *loca = xf_find_table(f, XF_TAG('l', 'o', 'c', 'a'));
    const XF_SfntTableEntry *glyf = xf_find_table(f, XF_TAG('g', 'l', 'y', 'f'));
    if (!loca || !glyf) return XF_SFNT_ERR_CORRUPT;

    uint32_t off0 = 0, off1 = 0;
    if (f->index_to_loc_format == 0u) {
        uint64_t pos = (uint64_t)gid * 2u;
        if (pos + 4u > loca->length) return XF_SFNT_ERR_CORRUPT;
        uint8_t buf[4];
        XF_SfntStatus st = xf_read_exact(f, (uint64_t)loca->offset + pos, buf, 4u);
        if (st != XF_SFNT_OK) return st;
        off0 = (uint32_t)read16(buf) * 2u;
        off1 = (uint32_t)read16(buf + 2) * 2u;
    } else if (f->index_to_loc_format == 1u) {
        uint64_t pos = (uint64_t)gid * 4u;
        if (pos + 8u > loca->length) return XF_SFNT_ERR_CORRUPT;
        uint8_t buf[8];
        XF_SfntStatus st = xf_read_exact(f, (uint64_t)loca->offset + pos, buf, 8u);
        if (st != XF_SFNT_OK) return st;
        off0 = read32(buf);
        off1 = read32(buf + 4);
    } else {
        return XF_SFNT_ERR_CORRUPT;
    }
    if (off0 > off1 || off1 > glyf->length) return XF_SFNT_ERR_CORRUPT;
    *out_glyf_base = glyf->offset;
    *out_off = off0;
    *out_len = off1 - off0;
    return XF_SFNT_OK;
}

XF_SfntStatus xf_glyf_load_bbox(XF_SfntFace *f, uint32_t gid, int16_t out_bbox[4], bool *out_empty) {
    if (f->has_active_vars && xf_find_table(f, XF_TAG('g', 'v', 'a', 'r'))) {
        XF_SfntOutline o = {0};
        XF_SfntStatus st = xf_glyf_load_outline(f, gid, &o, out_bbox, out_empty);
        xf_sfnt_free_outline(f, &o);
        return st;
    }
    uint32_t base = 0, off = 0, len = 0;
    XF_SfntStatus st = glyf_span(f, gid, &base, &off, &len);
    if (st != XF_SFNT_OK) return st;
    if (len == 0u) {
        out_bbox[0] = out_bbox[1] = out_bbox[2] = out_bbox[3] = 0;
        if (out_empty) *out_empty = true;
        return XF_SFNT_OK;
    }
    if (len < 10u) return XF_SFNT_ERR_CORRUPT;
    uint8_t hdr[10];
    st = xf_read_exact(f, (uint64_t)base + off, hdr, 10u);
    if (st != XF_SFNT_OK) return st;
    int16_t nc = read_i16(hdr);
    if (nc == 0) {
        out_bbox[0] = out_bbox[1] = out_bbox[2] = out_bbox[3] = 0;
        if (out_empty) *out_empty = true;
        return XF_SFNT_OK;
    }
    out_bbox[0] = read_i16(hdr + 2);
    out_bbox[1] = read_i16(hdr + 4);
    out_bbox[2] = read_i16(hdr + 6);
    out_bbox[3] = read_i16(hdr + 8);
    if (out_empty) *out_empty = false;
    return XF_SFNT_OK;
}

/* Decode packed gvar point numbers; returns count or UINT32_MAX on error.
 * If out_pts == NULL, only validates and advances *inout_p. */
static bool gvar_unpack_points(const uint8_t **inout_p, const uint8_t *end,
                               uint16_t *out_pts, uint32_t max_pts, uint32_t *out_count) {
    const uint8_t *p = *inout_p;
    if (p >= end) return false;
    uint32_t total = *p++;
    if (total & 0x80u) {
        if (p >= end) return false;
        total = ((total & 0x7Fu) << 8) | *p++;
    }
    if (total == 0u) {
        /* All points in glyph. */
        *out_count = 0u;
        *inout_p = p;
        return true;
    }
    if (total > max_pts) return false;
    uint32_t got = 0;
    uint16_t cur = 0;
    while (got < total) {
        if (p >= end) return false;
        uint8_t ctrl = *p++;
        bool words = (ctrl & 0x80u) != 0u;
        uint32_t run = (ctrl & 0x7Fu) + 1u;
        if (got + run > total) return false;
        for (uint32_t i = 0; i < run; ++i) {
            uint16_t delta = 0;
            if (words) {
                if ((size_t)(end - p) < 2u) return false;
                delta = read16(p);
                p += 2;
            } else {
                if (p >= end) return false;
                delta = *p++;
            }
            cur = (uint16_t)(cur + delta);
            if (out_pts) out_pts[got] = cur;
            ++got;
        }
    }
    *out_count = total;
    *inout_p = p;
    return true;
}

static bool gvar_unpack_deltas(const uint8_t **inout_p, const uint8_t *end,
                               int32_t *out_deltas, uint32_t count) {
    const uint8_t *p = *inout_p;
    uint32_t got = 0;
    while (got < count) {
        if (p >= end) return false;
        uint8_t ctrl = *p++;
        bool zero = (ctrl & 0x80u) != 0u;
        bool words = (ctrl & 0x40u) != 0u;
        uint32_t run = (ctrl & 0x3Fu) + 1u;
        if (got + run > count) return false;
        if (zero) {
            for (uint32_t i = 0; i < run; ++i) out_deltas[got++] = 0;
        } else if (words) {
            if ((size_t)(end - p) < run * 2u) return false;
            for (uint32_t i = 0; i < run; ++i) {
                out_deltas[got++] = read_i16(p);
                p += 2;
            }
        } else {
            if ((size_t)(end - p) < run) return false;
            for (uint32_t i = 0; i < run; ++i) {
                out_deltas[got++] = (int8_t)*p++;
            }
        }
    }
    *inout_p = p;
    return true;
}

static void iup_axis(const float *orig, float *cur, const uint8_t *touched,
                     uint32_t start, uint32_t end_incl) {
    int32_t first_t = -1;
    for (uint32_t i = start; i <= end_incl; ++i) {
        if (touched[i]) { first_t = (int32_t)i; break; }
    }
    if (first_t < 0) return;

    uint32_t count = end_incl - start + 1u;
    int32_t prev_t = first_t;
    for (uint32_t step = 1; step <= count; ++step) {
        uint32_t idx = start + ((uint32_t)(first_t - (int32_t)start) + step) % count;
        if (touched[idx]) {
            uint32_t p1 = (uint32_t)prev_t;
            uint32_t p2 = idx;
            float o1 = orig[p1], o2 = orig[p2];
            float d1 = cur[p1] - o1, d2 = cur[p2] - o2;
            float lo_o = o1 < o2 ? o1 : o2;
            float hi_o = o1 > o2 ? o1 : o2;
            float d_lo = o1 < o2 ? d1 : d2;
            float d_hi = o1 > o2 ? d1 : d2;
            uint32_t k = start + (p1 - start + 1u) % count;
            while (k != p2) {
                if (!touched[k]) {
                    float ok = orig[k];
                    float dk = 0.0f;
                    if (hi_o <= lo_o) dk = (ok <= lo_o) ? d_lo : d_hi;
                    else if (ok <= lo_o) dk = d_lo;
                    else if (ok >= hi_o) dk = d_hi;
                    else dk = d_lo + (d_hi - d_lo) * ((ok - lo_o) / (hi_o - lo_o));
                    cur[k] = ok + dk;
                }
                k = start + (k - start + 1u) % count;
            }
            prev_t = (int32_t)idx;
        }
    }
}

static XF_SfntStatus apply_gvar_simple(XF_SfntFace *f, uint32_t gid,
                                       const uint16_t *end_pts, uint16_t num_contours,
                                       float *px, float *py, uint32_t total_pts) {
    const XF_SfntTableEntry *gvar_e = xf_find_table(f, XF_TAG('g', 'v', 'a', 'r'));
    if (!gvar_e || gvar_e->length < 20u) return XF_SFNT_OK;

    uint8_t hdr[20];
    XF_SfntStatus st = xf_read_exact(f, gvar_e->offset, hdr, 20u);
    if (st != XF_SFNT_OK) return st;
    if (read16(hdr) != 1u) return XF_SFNT_OK;
    uint16_t axis_cnt = read16(hdr + 4);
    uint16_t shared_cnt = read16(hdr + 6);
    uint32_t shared_off = read32(hdr + 8);
    uint16_t glyph_cnt = read16(hdr + 12);
    uint16_t flags = read16(hdr + 14);
    uint32_t data_base = read32(hdr + 16);
    if (axis_cnt != f->axis_count || gid >= glyph_cnt) return XF_SFNT_OK;

    uint32_t off0 = 0, off1 = 0;
    if (flags & 1u) {
        uint64_t pos = 20u + (uint64_t)gid * 4u;
        if (pos + 8u > gvar_e->length) return XF_SFNT_ERR_CORRUPT;
        uint8_t ob[8];
        st = xf_read_exact(f, gvar_e->offset + pos, ob, 8u);
        if (st != XF_SFNT_OK) return st;
        off0 = read32(ob);
        off1 = read32(ob + 4);
    } else {
        uint64_t pos = 20u + (uint64_t)gid * 2u;
        if (pos + 4u > gvar_e->length) return XF_SFNT_ERR_CORRUPT;
        uint8_t ob[4];
        st = xf_read_exact(f, gvar_e->offset + pos, ob, 4u);
        if (st != XF_SFNT_OK) return st;
        off0 = (uint32_t)read16(ob) * 2u;
        off1 = (uint32_t)read16(ob + 2) * 2u;
    }
    if (off0 == off1) return XF_SFNT_OK;
    if (off0 > off1 || (uint64_t)data_base + off1 > gvar_e->length) return XF_SFNT_ERR_CORRUPT;

    uint32_t var_len = off1 - off0;
    uint8_t *vbuf = xf_face_alloc(f, var_len);
    if (!vbuf) return XF_SFNT_ERR_NOMEM;
    st = xf_read_exact(f, (uint64_t)gvar_e->offset + data_base + off0, vbuf, var_len);
    if (st != XF_SFNT_OK) { xf_face_free(f, vbuf); return st; }

    uint8_t *shared_buf = NULL;
    size_t shared_bytes = (size_t)shared_cnt * axis_cnt * 2u;
    if (shared_bytes > 0u && (uint64_t)shared_off + shared_bytes <= gvar_e->length) {
        shared_buf = xf_face_alloc(f, shared_bytes);
        if (!shared_buf) { xf_face_free(f, vbuf); return XF_SFNT_ERR_NOMEM; }
        st = xf_read_exact(f, (uint64_t)gvar_e->offset + shared_off, shared_buf, shared_bytes);
        if (st != XF_SFNT_OK) {
            xf_face_free(f, shared_buf);
            xf_face_free(f, vbuf);
            return st;
        }
    }

    size_t work_bytes = (size_t)total_pts * (sizeof(float) * 4u + sizeof(uint16_t) * 2u +
                                             sizeof(int32_t) * 2u + 1u);
    uint8_t *work = xf_face_alloc(f, work_bytes);
    if (!work) {
        xf_face_free(f, shared_buf);
        xf_face_free(f, vbuf);
        return XF_SFNT_ERR_NOMEM;
    }
    float *orig_x = (float *)work;
    float *orig_y = orig_x + total_pts;
    float *cur_x = orig_y + total_pts;
    float *cur_y = cur_x + total_pts;
    int32_t *dx = (int32_t *)(cur_y + total_pts);
    int32_t *dy = dx + total_pts;
    uint16_t *shared_pts = (uint16_t *)(dy + total_pts);
    uint16_t *priv_pts = shared_pts + total_pts;
    uint8_t *touched = (uint8_t *)(priv_pts + total_pts);
    memcpy(orig_x, px, total_pts * sizeof(float));
    memcpy(orig_y, py, total_pts * sizeof(float));

    if (var_len >= 4u) {
        uint16_t tuple_cnt_raw = read16(vbuf);
        uint16_t serial_off = read16(vbuf + 2);
        bool has_shared_pts = (tuple_cnt_raw & 0x8000u) != 0u;
        uint16_t tuple_cnt = tuple_cnt_raw & 0x0FFFu;
        if (serial_off <= var_len) {
            const uint8_t *sp = vbuf + serial_off;
            const uint8_t *send = vbuf + var_len;
            uint32_t shared_pt_cnt = 0;
            bool ok = true;
            if (has_shared_pts) {
                ok = gvar_unpack_points(&sp, send, shared_pts, total_pts, &shared_pt_cnt);
            }
            const uint8_t *hp = vbuf + 4;
            for (uint16_t ti = 0; ok && ti < tuple_cnt; ++ti) {
                if ((size_t)((vbuf + serial_off) - hp) < 4u) break;
                uint16_t tsize = read16(hp);
                uint16_t tidx = read16(hp + 2);
                hp += 4;
                if ((size_t)(send - sp) < tsize) break;
                const uint8_t *t_data = sp;
                const uint8_t *t_end = sp + tsize;
                sp += tsize;

                const uint8_t *peak_ptr = NULL;
                const uint8_t *inter_start = NULL;
                const uint8_t *inter_end = NULL;
                if (tidx & GVAR_EMBEDDED_PEAK) {
                    if ((size_t)((vbuf + serial_off) - hp) < (size_t)axis_cnt * 2u) break;
                    peak_ptr = hp;
                    hp += (size_t)axis_cnt * 2u;
                } else {
                    uint16_t sidx = tidx & GVAR_TUPLE_INDEX_MASK;
                    if (shared_buf && sidx < shared_cnt) {
                        peak_ptr = shared_buf + (size_t)sidx * axis_cnt * 2u;
                    }
                }
                if (tidx & GVAR_INTERMEDIATE_REGION) {
                    if ((size_t)((vbuf + serial_off) - hp) < (size_t)axis_cnt * 4u) break;
                    inter_start = hp;
                    inter_end = hp + (size_t)axis_cnt * 2u;
                    hp += (size_t)axis_cnt * 4u;
                }
                if (!peak_ptr) continue;

                float scalar = 1.0f;
                for (uint16_t a = 0; a < axis_cnt; ++a) {
                    float pk = (float)read_i16(peak_ptr + a * 2u) / 16384.0f;
                    float coord = (float)f->norm_coords[a] / 16384.0f;
                    if (pk == 0.0f) continue;
                    if (coord == 0.0f) { scalar = 0.0f; break; }
                    if (inter_start) {
                        float st_v = (float)read_i16(inter_start + a * 2u) / 16384.0f;
                        float en_v = (float)read_i16(inter_end + a * 2u) / 16384.0f;
                        if (coord < st_v || coord > en_v) { scalar = 0.0f; break; }
                        if (coord < pk && pk > st_v) scalar *= (coord - st_v) / (pk - st_v);
                        else if (coord > pk && en_v > pk) scalar *= (en_v - coord) / (en_v - pk);
                    } else {
                        if ((pk > 0.0f && (coord < 0.0f || coord > pk)) ||
                            (pk < 0.0f && (coord > 0.0f || coord < pk))) {
                            scalar = 0.0f;
                            break;
                        }
                        if (coord != pk) scalar *= coord / pk;
                    }
                }
                if (scalar <= 0.0f) continue;

                uint32_t pt_cnt = shared_pt_cnt;
                const uint16_t *pts = shared_pts;
                if (tidx & GVAR_PRIVATE_POINTS) {
                    if (!gvar_unpack_points(&t_data, t_end, priv_pts, total_pts, &pt_cnt)) break;
                    pts = priv_pts;
                }
                uint32_t d_cnt = (pt_cnt == 0u) ? total_pts : pt_cnt;
                if (!gvar_unpack_deltas(&t_data, t_end, dx, d_cnt) ||
                    !gvar_unpack_deltas(&t_data, t_end, dy, d_cnt)) break;

                if (pt_cnt == 0u) {
                    for (uint32_t i = 0; i < total_pts; ++i) {
                        px[i] += (float)dx[i] * scalar;
                        py[i] += (float)dy[i] * scalar;
                    }
                } else {
                    memcpy(cur_x, orig_x, total_pts * sizeof(float));
                    memcpy(cur_y, orig_y, total_pts * sizeof(float));
                    memset(touched, 0, total_pts);
                    for (uint32_t i = 0; i < pt_cnt; ++i) {
                        uint16_t pid = pts[i];
                        if (pid < total_pts) {
                            cur_x[pid] += (float)dx[i] * scalar;
                            cur_y[pid] += (float)dy[i] * scalar;
                            touched[pid] = 1u;
                        }
                    }
                    uint32_t c_start = 0;
                    for (uint16_t c = 0; c < num_contours; ++c) {
                        uint32_t c_end = end_pts[c];
                        if (c_end >= c_start && c_end < total_pts) {
                            iup_axis(orig_x, cur_x, touched, c_start, c_end);
                            iup_axis(orig_y, cur_y, touched, c_start, c_end);
                        }
                        c_start = c_end + 1u;
                    }
                    for (uint32_t i = 0; i < total_pts; ++i) {
                        px[i] += cur_x[i] - orig_x[i];
                        py[i] += cur_y[i] - orig_y[i];
                    }
                }
            }
        }
    }

    xf_face_free(f, work);
    xf_face_free(f, shared_buf);
    xf_face_free(f, vbuf);
    return XF_SFNT_OK;
}

static XF_SfntStatus load_glyf_recursive(XF_SfntFace *f, uint32_t gid, XF_SfntOutline *out,
                                         int16_t *out_bbox, bool *out_empty, unsigned depth) {
    if (depth > 16u) return XF_SFNT_ERR_CORRUPT;
    uint32_t base = 0, off = 0, len = 0;
    XF_SfntStatus st = glyf_span(f, gid, &base, &off, &len);
    if (st != XF_SFNT_OK) return st;
    if (len == 0u) {
        if (out_bbox) out_bbox[0] = out_bbox[1] = out_bbox[2] = out_bbox[3] = 0;
        if (out_empty) *out_empty = true;
        return XF_SFNT_OK;
    }
    if (len < 10u) return XF_SFNT_ERR_CORRUPT;

    uint8_t stack_buf[512];
    const uint8_t *buf = NULL;
    bool buf_owned = false;
    const uint8_t *mem = f->owned_sfnt ? f->owned_sfnt : f->stream.memory;
    if (mem) {
        uint64_t mem_sz = f->owned_sfnt ? (uint64_t)f->owned_sfnt_size : f->stream.size;
        uint64_t abs_off = (uint64_t)base + (uint64_t)off;
        if (abs_off > mem_sz || (uint64_t)len > mem_sz - abs_off) return XF_SFNT_ERR_CORRUPT;
        buf = mem + abs_off;
    } else if (len <= sizeof(stack_buf)) {
        st = xf_read_exact(f, (uint64_t)base + off, stack_buf, len);
        if (st != XF_SFNT_OK) return st;
        buf = stack_buf;
    } else {
        uint8_t *heap_buf = xf_face_alloc(f, len);
        if (!heap_buf) return XF_SFNT_ERR_NOMEM;
        st = xf_read_exact(f, (uint64_t)base + off, heap_buf, len);
        if (st != XF_SFNT_OK) {
            xf_face_free(f, heap_buf);
            return st;
        }
        buf = heap_buf;
        buf_owned = true;
    }

    int16_t nc = read_i16(buf);
    int16_t hdr_bbox[4] = {
        read_i16(buf + 2), read_i16(buf + 4), read_i16(buf + 6), read_i16(buf + 8)
    };
    if (out_bbox) memcpy(out_bbox, hdr_bbox, sizeof(hdr_bbox));
    if (nc == 0) {
        if (out_empty) *out_empty = true;
        if (buf_owned) xf_face_free(f, (void *)buf);
        return XF_SFNT_OK;
    }
    if (out_empty) *out_empty = false;

    if (nc > 0) {
        uint16_t num_contours = (uint16_t)nc;
        size_t pos = 10u + (size_t)num_contours * 2u;
        if (pos + 2u > len) { if (buf_owned) xf_face_free(f, (void *)buf); return XF_SFNT_ERR_CORRUPT; }
        uint16_t instr_len = read16(buf + pos);
        pos += 2u + instr_len;
        if (pos > len) { if (buf_owned) xf_face_free(f, (void *)buf); return XF_SFNT_ERR_CORRUPT; }

        uint16_t prev_end = 0;
        for (uint16_t c = 0; c < num_contours; ++c) {
            uint16_t ep = read16(buf + 10u + c * 2u);
            if (c > 0u && ep < prev_end) { if (buf_owned) xf_face_free(f, (void *)buf); return XF_SFNT_ERR_CORRUPT; }
            prev_end = ep;
        }
        uint32_t n_pts = (uint32_t)prev_end + 1u;
        uint32_t alloc_pts = n_pts + 4u; /* +4 phantom points for gvar */
        size_t pts_mem_bytes = (size_t)alloc_pts * (sizeof(float) * 2u + 1u) +
                               (size_t)num_contours * sizeof(uint16_t);
        float stack_pmem[512];
        uint8_t *pmem = NULL;
        bool pmem_owned = false;
        if (pts_mem_bytes <= sizeof(stack_pmem)) {
            pmem = (uint8_t *)stack_pmem;
        } else {
            pmem = xf_face_alloc(f, pts_mem_bytes);
            if (!pmem) { if (buf_owned) xf_face_free(f, (void *)buf); return XF_SFNT_ERR_NOMEM; }
            pmem_owned = true;
        }

        float *px = (float *)pmem;
        float *py = px + alloc_pts;
        uint16_t *end_pts = (uint16_t *)(py + alloc_pts);
        uint8_t *flags = (uint8_t *)(end_pts + num_contours);
        for (uint16_t c = 0; c < num_contours; ++c) end_pts[c] = read16(buf + 10u + c * 2u);

        for (uint32_t i = 0; i < n_pts; ) {
            if (pos >= len) { if (pmem_owned) xf_face_free(f, pmem); if (buf_owned) xf_face_free(f, (void *)buf); return XF_SFNT_ERR_CORRUPT; }
            uint8_t fl = buf[pos++];
            flags[i++] = fl;
            if (fl & TT_REPEAT) {
                if (pos >= len) { if (pmem_owned) xf_face_free(f, pmem); if (buf_owned) xf_face_free(f, (void *)buf); return XF_SFNT_ERR_CORRUPT; }
                uint8_t rep = buf[pos++];
                if (i + rep > n_pts) { if (pmem_owned) xf_face_free(f, pmem); if (buf_owned) xf_face_free(f, (void *)buf); return XF_SFNT_ERR_CORRUPT; }
                for (uint8_t r = 0; r < rep; ++r) flags[i++] = fl;
            }
        }

        int32_t cur_x = 0;
        for (uint32_t i = 0; i < n_pts; ++i) {
            uint8_t fl = flags[i];
            if (fl & TT_X_SHORT) {
                if (pos >= len) { if (pmem_owned) xf_face_free(f, pmem); if (buf_owned) xf_face_free(f, (void *)buf); return XF_SFNT_ERR_CORRUPT; }
                int32_t d = buf[pos++];
                cur_x += (fl & TT_X_SAME_OR_POS) ? d : -d;
            } else if (!(fl & TT_X_SAME_OR_POS)) {
                if (pos + 2u > len) { if (pmem_owned) xf_face_free(f, pmem); if (buf_owned) xf_face_free(f, (void *)buf); return XF_SFNT_ERR_CORRUPT; }
                cur_x += read_i16(buf + pos);
                pos += 2u;
            }
            px[i] = (float)cur_x;
        }

        int32_t cur_y = 0;
        for (uint32_t i = 0; i < n_pts; ++i) {
            uint8_t fl = flags[i];
            if (fl & TT_Y_SHORT) {
                if (pos >= len) { if (pmem_owned) xf_face_free(f, pmem); if (buf_owned) xf_face_free(f, (void *)buf); return XF_SFNT_ERR_CORRUPT; }
                int32_t d = buf[pos++];
                cur_y += (fl & TT_Y_SAME_OR_POS) ? d : -d;
            } else if (!(fl & TT_Y_SAME_OR_POS)) {
                if (pos + 2u > len) { if (pmem_owned) xf_face_free(f, pmem); if (buf_owned) xf_face_free(f, (void *)buf); return XF_SFNT_ERR_CORRUPT; }
                cur_y += read_i16(buf + pos);
                pos += 2u;
            }
            py[i] = (float)cur_y;
        }

        if (f->has_active_vars) {
            int32_t adv_fu = 0;
            (void)xf_sfnt_glyph_advance(f, gid, &adv_fu);
            px[n_pts] = 0.0f;            py[n_pts] = 0.0f;
            px[n_pts + 1u] = (float)adv_fu; py[n_pts + 1u] = 0.0f;
            px[n_pts + 2u] = 0.0f;       py[n_pts + 2u] = (float)f->info.ascender;
            px[n_pts + 3u] = 0.0f;       py[n_pts + 3u] = (float)f->info.descender;
            st = apply_gvar_simple(f, gid, end_pts, num_contours, px, py, alloc_pts);
            if (st != XF_SFNT_OK) {
                if (pmem_owned) xf_face_free(f, pmem);
                if (buf_owned) xf_face_free(f, (void *)buf);
                return st;
            }
        }

        uint32_t c_start = 0;
        for (uint16_t c = 0; c < num_contours && st == XF_SFNT_OK; ++c) {
            uint32_t c_end = end_pts[c];
            if (c_end < c_start) { c_start = c_end + 1u; continue; }
            if (c_start == c_end) { c_start = c_end + 1u; continue; }

            float sx = 0.0f, sy = 0.0f;
            uint32_t iter_start = c_start;
            uint32_t iter_end = c_end;
            bool first_on = (flags[c_start] & TT_ON_CURVE) != 0u;
            bool last_on  = (flags[c_end] & TT_ON_CURVE) != 0u;
            if (first_on) {
                sx = px[c_start]; sy = py[c_start];
                iter_start = c_start + 1u;
            } else if (last_on) {
                sx = px[c_end]; sy = py[c_end];
                iter_end = c_end - 1u;
            } else {
                sx = 0.5f * (px[c_end] + px[c_start]);
                sy = 0.5f * (py[c_end] + py[c_start]);
            }

            st = xf_outline_push(f, out, XF_PATH_MOVE, sx, sy, 0, 0, 0, 0);
            float last_x = sx, last_y = sy;
            bool have_ctrl = false;
            float cx = 0.0f, cy = 0.0f;

            for (uint32_t i = iter_start; i <= iter_end && st == XF_SFNT_OK; ++i) {
                float x = px[i], y = py[i];
                if (flags[i] & TT_ON_CURVE) {
                    if (have_ctrl) {
                        st = xf_outline_push(f, out, XF_PATH_QUAD, cx, cy, x, y, 0, 0);
                        have_ctrl = false;
                    } else if (x != last_x || y != last_y) {
                        st = xf_outline_push(f, out, XF_PATH_LINE, x, y, 0, 0, 0, 0);
                    }
                    last_x = x; last_y = y;
                } else {
                    if (have_ctrl) {
                        float mx = 0.5f * (cx + x), my = 0.5f * (cy + y);
                        st = xf_outline_push(f, out, XF_PATH_QUAD, cx, cy, mx, my, 0, 0);
                        last_x = mx; last_y = my;
                    }
                    cx = x; cy = y;
                    have_ctrl = true;
                }
            }
            if (st == XF_SFNT_OK && have_ctrl) {
                st = xf_outline_push(f, out, XF_PATH_QUAD, cx, cy, sx, sy, 0, 0);
            } else if (st == XF_SFNT_OK && (last_x != sx || last_y != sy)) {
                st = xf_outline_push(f, out, XF_PATH_LINE, sx, sy, 0, 0, 0, 0);
            }
            if (st == XF_SFNT_OK) {
                st = xf_outline_push(f, out, XF_PATH_CLOSE, 0, 0, 0, 0, 0, 0);
            }
            c_start = c_end + 1u;
        }

        if (st == XF_SFNT_OK && f->has_active_vars && out_bbox) {
            xf_outline_compute_bounds(out);
            if (out->has_bounds) {
                out_bbox[0] = (int16_t)floorf(out->xmin);
                out_bbox[1] = (int16_t)floorf(out->ymin);
                out_bbox[2] = (int16_t)ceilf(out->xmax);
                out_bbox[3] = (int16_t)ceilf(out->ymax);
            }
        }
        if (pmem_owned) xf_face_free(f, pmem);
        if (buf_owned) xf_face_free(f, (void *)buf);
        return st;
    }

    /* Composite glyph (nc < 0). */
    size_t pos = 10u;
    uint16_t comp_flags = COMP_MORE_COMPONENTS;
    while ((comp_flags & COMP_MORE_COMPONENTS) && st == XF_SFNT_OK) {
        if (pos + 4u > len) { st = XF_SFNT_ERR_CORRUPT; break; }
        comp_flags = read16(buf + pos);
        uint16_t sub_gid = read16(buf + pos + 2u);
        pos += 4u;

        float dx = 0.0f, dy = 0.0f;
        if (comp_flags & COMP_ARGS_WORDS) {
            if (pos + 4u > len) { st = XF_SFNT_ERR_CORRUPT; break; }
            if (comp_flags & COMP_ARGS_XY) {
                dx = (float)read_i16(buf + pos);
                dy = (float)read_i16(buf + pos + 2u);
            }
            pos += 4u;
        } else {
            if (pos + 2u > len) { st = XF_SFNT_ERR_CORRUPT; break; }
            if (comp_flags & COMP_ARGS_XY) {
                dx = (float)(int8_t)buf[pos];
                dy = (float)(int8_t)buf[pos + 1u];
            }
            pos += 2u;
        }

        float xx = 1.0f, xy = 0.0f, yx = 0.0f, yy = 1.0f;
        if (comp_flags & COMP_HAVE_SCALE) {
            if (pos + 2u > len) { st = XF_SFNT_ERR_CORRUPT; break; }
            xx = yy = (float)read_i16(buf + pos) / 16384.0f;
            pos += 2u;
        } else if (comp_flags & COMP_HAVE_XY_SCALE) {
            if (pos + 4u > len) { st = XF_SFNT_ERR_CORRUPT; break; }
            xx = (float)read_i16(buf + pos) / 16384.0f;
            yy = (float)read_i16(buf + pos + 2u) / 16384.0f;
            pos += 4u;
        } else if (comp_flags & COMP_HAVE_2X2) {
            if (pos + 8u > len) { st = XF_SFNT_ERR_CORRUPT; break; }
            xx = (float)read_i16(buf + pos) / 16384.0f;
            xy = (float)read_i16(buf + pos + 2u) / 16384.0f;
            yx = (float)read_i16(buf + pos + 4u) / 16384.0f;
            yy = (float)read_i16(buf + pos + 6u) / 16384.0f;
            pos += 8u;
        }

        if ((comp_flags & COMP_SCALED_OFFSET) && !(comp_flags & COMP_UNSCALED_OFFSET)) {
            float sx = hypotf(xx, xy);
            float sy = hypotf(yx, yy);
            dx *= sx;
            dy *= sy;
        }

        XF_SfntOutline sub = {0};
        st = load_glyf_recursive(f, sub_gid, &sub, NULL, NULL, depth + 1u);
        if (st == XF_SFNT_OK) {
            for (size_t i = 0; i < sub.count && st == XF_SFNT_OK; ++i) {
                XF_OutlineOp op = sub.ops[i];
                size_t pairs = 0;
                if (op.verb == XF_PATH_MOVE || op.verb == XF_PATH_LINE) pairs = 1u;
                else if (op.verb == XF_PATH_QUAD) pairs = 2u;
                else if (op.verb == XF_PATH_CUBIC) pairs = 3u;
                for (size_t k = 0; k < pairs; ++k) {
                    float x = op.pts[k * 2u], y = op.pts[k * 2u + 1u];
                    op.pts[k * 2u]      = xx * x + yx * y + dx;
                    op.pts[k * 2u + 1u] = xy * x + yy * y + dy;
                }
                st = xf_outline_push(f, out, (XF_PathVerb)op.verb,
                                     op.pts[0], op.pts[1], op.pts[2],
                                     op.pts[3], op.pts[4], op.pts[5]);
            }
        }
        xf_sfnt_free_outline(f, &sub);
    }

    if (st == XF_SFNT_OK && f->has_active_vars && out_bbox) {
        xf_outline_compute_bounds(out);
        if (out->has_bounds) {
            out_bbox[0] = (int16_t)floorf(out->xmin);
            out_bbox[1] = (int16_t)floorf(out->ymin);
            out_bbox[2] = (int16_t)ceilf(out->xmax);
            out_bbox[3] = (int16_t)ceilf(out->ymax);
        }
    }
    if (buf_owned) xf_face_free(f, (void *)buf);
    return st;
}

XF_SfntStatus xf_glyf_load_outline(XF_SfntFace *f, uint32_t gid, XF_SfntOutline *out,
                                   int16_t *out_bbox, bool *out_empty) {
    xf_outline_reset(out);
    XF_SfntStatus st = load_glyf_recursive(f, gid, out, out_bbox, out_empty, 0u);
    if (st != XF_SFNT_OK) {
        xf_sfnt_free_outline(f, out);
        return st;
    }
    xf_outline_compute_bounds(out);
    return XF_SFNT_OK;
}
