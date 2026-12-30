/* XFont | X F O N T | 2026-12-30
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "sfnt_internal.h"
#include <math.h>

static uint32_t read_off_n(const uint8_t *p, uint8_t off_size) {
    uint32_t v = 0;
    for (uint8_t i = 0; i < off_size; ++i) v = (v << 8) | p[i];
    return v;
}

static int32_t cff_subr_bias(uint32_t count) {
    if (count < 1240u) return 107;
    if (count < 33900u) return 1131;
    return 32768;
}

XF_SfntStatus xf_cff_index_parse(XF_SfntFace *f, uint32_t cff_base, uint32_t cff_len,
                                 uint32_t pos, XF_CffIndex *out, uint32_t *out_next_pos) {
    *out = (XF_CffIndex){0};
    if (pos + 2u > cff_len) return XF_SFNT_ERR_CORRUPT;
    uint8_t hdr[3];
    XF_SfntStatus st = xf_read_exact(f, (uint64_t)cff_base + pos, hdr, 2u);
    if (st != XF_SFNT_OK) return st;
    uint16_t count = read16(hdr);
    if (count == 0u) {
        out->offset = pos;
        if (out_next_pos) *out_next_pos = pos + 2u;
        return XF_SFNT_OK;
    }
    if (pos + 3u > cff_len) return XF_SFNT_ERR_CORRUPT;
    st = xf_read_exact(f, (uint64_t)cff_base + pos + 2u, &hdr[2], 1u);
    if (st != XF_SFNT_OK) return st;
    uint8_t off_size = hdr[2];
    if (off_size < 1u || off_size > 4u) return XF_SFNT_ERR_CORRUPT;

    uint64_t offsets_pos = (uint64_t)pos + 3u;
    uint64_t offsets_bytes = (uint64_t)(count + 1u) * off_size;
    uint64_t data_pos = offsets_pos + offsets_bytes;
    if (data_pos > cff_len) return XF_SFNT_ERR_CORRUPT;

    uint8_t b0[4], b_last[4];
    st = xf_read_exact(f, (uint64_t)cff_base + offsets_pos, b0, off_size);
    if (st != XF_SFNT_OK) return st;
    st = xf_read_exact(f, (uint64_t)cff_base + offsets_pos + (uint64_t)count * off_size, b_last, off_size);
    if (st != XF_SFNT_OK) return st;

    uint32_t first_off = read_off_n(b0, off_size);
    uint32_t last_off  = read_off_n(b_last, off_size);
    if (first_off != 1u || last_off < 1u) return XF_SFNT_ERR_CORRUPT;
    uint64_t end_pos = data_pos + (last_off - 1u);
    if (end_pos > cff_len) return XF_SFNT_ERR_CORRUPT;

    out->offset = pos;
    out->count = count;
    out->off_size = off_size;
    out->offsets_pos = (uint32_t)offsets_pos;
    out->data_pos = (uint32_t)data_pos;
    out->last_off = last_off;
    if (out_next_pos) *out_next_pos = (uint32_t)end_pos;
    return XF_SFNT_OK;
}

XF_SfntStatus xf_cff_index_item(XF_SfntFace *f, uint32_t cff_base, const XF_CffIndex *idx,
                                uint32_t item, uint32_t *out_off, uint32_t *out_len) {
    if (item >= idx->count) return XF_SFNT_ERR_CORRUPT;
    uint8_t buf[8];
    uint64_t pos = (uint64_t)cff_base + idx->offsets_pos + (uint64_t)item * idx->off_size;
    XF_SfntStatus st = xf_read_exact(f, pos, buf, (size_t)idx->off_size * 2u);
    if (st != XF_SFNT_OK) return st;
    uint32_t off0 = read_off_n(buf, idx->off_size);
    uint32_t off1 = read_off_n(buf + idx->off_size, idx->off_size);
    if (off0 < 1u || off0 > off1 || off1 > idx->last_off) return XF_SFNT_ERR_CORRUPT;
    *out_off = idx->data_pos + (off0 - 1u);
    *out_len = off1 - off0;
    return XF_SFNT_OK;
}

/* Parse a CFF DICT real operand (b0 == 30). */
static bool cff_dict_real(const uint8_t **inout_p, const uint8_t *end, double *out_val) {
    const uint8_t *p = *inout_p;
    char s[64];
    size_t slen = 0;
    bool done = false;
    while (!done) {
        if (p >= end) return false;
        uint8_t byte = *p++;
        for (int shift = 4; shift >= 0; shift -= 4) {
            uint8_t nib = (byte >> shift) & 0x0Fu;
            if (nib == 0x0Fu) { done = true; break; }
            if (slen + 4u >= sizeof(s)) return false;
            if (nib <= 9u) s[slen++] = (char)('0' + nib);
            else if (nib == 0x0Au) s[slen++] = '.';
            else if (nib == 0x0Bu) s[slen++] = 'e';
            else if (nib == 0x0Cu) { s[slen++] = 'e'; s[slen++] = '-'; }
            else if (nib == 0x0Eu) s[slen++] = '-';
            else if (nib == 0x0Du) return false;
        }
    }
    s[slen] = '\0';
    /* Minimal locale-independent real parser. */
    double sign = 1.0, val = 0.0, frac = 0.1;
    size_t i = 0;
    if (s[i] == '-') { sign = -1.0; ++i; }
    while (s[i] >= '0' && s[i] <= '9') { val = val * 10.0 + (double)(s[i++] - '0'); }
    if (s[i] == '.') {
        ++i;
        while (s[i] >= '0' && s[i] <= '9') { val += (double)(s[i++] - '0') * frac; frac *= 0.1; }
    }
    int exp_sign = 1, exp_val = 0;
    if (s[i] == 'e') {
        ++i;
        if (s[i] == '-') { exp_sign = -1; ++i; }
        while (s[i] >= '0' && s[i] <= '9') {
            if (exp_val < 1000) exp_val = exp_val * 10 + (s[i] - '0');
            ++i;
        }
    }
    val *= sign;
    if (exp_val) val *= pow(10.0, (double)(exp_sign * exp_val));
    *out_val = val;
    *inout_p = p;
    return true;
}

typedef struct {
    int32_t charset_off;
    int32_t charstrings_off;
    int32_t private_size;
    int32_t private_off;
    int32_t fdarray_off;
    int32_t fdselect_off;
    int32_t subrs_off;
    int32_t default_width_x;
    int32_t nominal_width_x;
    double font_matrix_0;
    bool has_font_matrix;
    bool has_bbox;
    int16_t bbox[4];
    bool is_cid;
} XF_CffDictValues;

static XF_SfntStatus cff_parse_dict(const uint8_t *data, uint32_t len, XF_CffDictValues *out) {
    double ops[48];
    int sp = 0;
    const uint8_t *p = data;
    const uint8_t *end = data + len;
    while (p < end) {
        uint8_t b0 = *p++;
        if (b0 <= 21u) {
            uint32_t op = b0;
            if (b0 == 12u) {
                if (p >= end) return XF_SFNT_ERR_CORRUPT;
                op = 0x0C00u | *p++;
            }
            switch (op) {
                case 5u: /* FontBBox */
                    if (sp >= 4) {
                        out->has_bbox = true;
                        out->bbox[0] = (int16_t)lround(ops[0]);
                        out->bbox[1] = (int16_t)lround(ops[1]);
                        out->bbox[2] = (int16_t)lround(ops[2]);
                        out->bbox[3] = (int16_t)lround(ops[3]);
                    }
                    break;
                case 15u: /* charset */
                    if (sp >= 1) out->charset_off = (int32_t)llround(ops[0]);
                    break;
                case 17u: /* CharStrings */
                    if (sp >= 1) out->charstrings_off = (int32_t)llround(ops[0]);
                    break;
                case 18u: /* Private: size offset */
                    if (sp >= 2) {
                        out->private_size = (int32_t)llround(ops[0]);
                        out->private_off  = (int32_t)llround(ops[1]);
                    }
                    break;
                case 19u: /* Subrs (relative to Private DICT) */
                    if (sp >= 1) out->subrs_off = (int32_t)llround(ops[0]);
                    break;
                case 20u: /* defaultWidthX */
                    if (sp >= 1) out->default_width_x = (int32_t)llround(ops[0]);
                    break;
                case 21u: /* nominalWidthX */
                    if (sp >= 1) out->nominal_width_x = (int32_t)llround(ops[0]);
                    break;
                case 0x0C07u: /* FontMatrix */
                    if (sp >= 6 && ops[0] > 0.0) {
                        out->has_font_matrix = true;
                        out->font_matrix_0 = ops[0];
                    }
                    break;
                case 0x0C1Eu: /* ROS */
                    out->is_cid = true;
                    break;
                case 0x0C24u: /* FDArray */
                    if (sp >= 1) out->fdarray_off = (int32_t)llround(ops[0]);
                    break;
                case 0x0C25u: /* FDSelect */
                    if (sp >= 1) out->fdselect_off = (int32_t)llround(ops[0]);
                    break;
                default:
                    break;
            }
            sp = 0;
        } else if (b0 == 28u) {
            if ((size_t)(end - p) < 2u) return XF_SFNT_ERR_CORRUPT;
            if (sp < 48) ops[sp++] = (double)read_i16(p);
            p += 2;
        } else if (b0 == 29u) {
            if ((size_t)(end - p) < 4u) return XF_SFNT_ERR_CORRUPT;
            if (sp < 48) ops[sp++] = (double)read_i32(p);
            p += 4;
        } else if (b0 == 30u) {
            double rv = 0.0;
            if (!cff_dict_real(&p, end, &rv)) return XF_SFNT_ERR_CORRUPT;
            if (sp < 48) ops[sp++] = rv;
        } else if (b0 >= 32u && b0 <= 246u) {
            if (sp < 48) ops[sp++] = (double)((int)b0 - 139);
        } else if (b0 >= 247u && b0 <= 250u) {
            if (p >= end) return XF_SFNT_ERR_CORRUPT;
            if (sp < 48) ops[sp++] = (double)(((int)b0 - 247) * 256 + (int)*p + 108);
            ++p;
        } else if (b0 >= 251u && b0 <= 254u) {
            if (p >= end) return XF_SFNT_ERR_CORRUPT;
            if (sp < 48) ops[sp++] = (double)(-((int)b0 - 251) * 256 - (int)*p - 108);
            ++p;
        } else {
            return XF_SFNT_ERR_CORRUPT;
        }
    }
    return XF_SFNT_OK;
}

static XF_SfntStatus cff_parse_private(XF_SfntFace *f, int32_t priv_off, int32_t priv_size,
                                       XF_CffFontDict *fd) {
    *fd = (XF_CffFontDict){0};
    if (priv_size <= 0 || priv_off <= 0) return XF_SFNT_OK;
    if ((uint64_t)priv_off + (uint32_t)priv_size > f->cff_length) return XF_SFNT_ERR_CORRUPT;
    fd->private_offset = (uint32_t)priv_off;
    fd->private_size   = (uint32_t)priv_size;

    uint8_t *pbuf = xf_face_alloc(f, (size_t)priv_size);
    if (!pbuf) return XF_SFNT_ERR_NOMEM;
    XF_SfntStatus st = xf_read_exact(f, (uint64_t)f->cff_offset + (uint32_t)priv_off, pbuf, (size_t)priv_size);
    if (st != XF_SFNT_OK) { xf_face_free(f, pbuf); return st; }

    XF_CffDictValues dv = { .subrs_off = -1 };
    st = cff_parse_dict(pbuf, (uint32_t)priv_size, &dv);
    xf_face_free(f, pbuf);
    if (st != XF_SFNT_OK) return st;

    fd->default_width_x = dv.default_width_x;
    fd->nominal_width_x = dv.nominal_width_x;
    if (dv.subrs_off >= 0) {
        uint64_t sub_pos = (uint64_t)fd->private_offset + (uint32_t)dv.subrs_off;
        if (sub_pos >= f->cff_length) return XF_SFNT_ERR_CORRUPT;
        st = xf_cff_index_parse(f, f->cff_offset, f->cff_length, (uint32_t)sub_pos,
                                &fd->local_subrs, NULL);
        if (st != XF_SFNT_OK) return st;
        fd->has_local_subrs = true;
    }
    return XF_SFNT_OK;
}

XF_SfntStatus xf_cff_init(XF_SfntFace *f, uint32_t cff_offset, uint32_t cff_length, bool raw_cff) {
    if (cff_length < 4u) return XF_SFNT_ERR_CORRUPT;
    uint8_t hdr[4];
    XF_SfntStatus st = xf_read_exact(f, cff_offset, hdr, 4u);
    if (st != XF_SFNT_OK) return st;
    if (hdr[0] != 1u || hdr[1] != 0u || hdr[2] < 4u || hdr[2] > cff_length ||
        hdr[3] < 1u || hdr[3] > 4u) {
        return XF_SFNT_ERR_UNSUPPORTED;
    }

    f->raw_cff = raw_cff;
    f->cff_offset = cff_offset;
    f->cff_length = cff_length;
    f->info.is_cff = true;

    uint32_t pos = hdr[2];
    XF_CffIndex name_idx, top_idx, str_idx;
    st = xf_cff_index_parse(f, cff_offset, cff_length, pos, &name_idx, &pos);
    if (st != XF_SFNT_OK) return st;
    st = xf_cff_index_parse(f, cff_offset, cff_length, pos, &top_idx, &pos);
    if (st != XF_SFNT_OK) return st;
    if (top_idx.count < 1u) return XF_SFNT_ERR_CORRUPT;
    st = xf_cff_index_parse(f, cff_offset, cff_length, pos, &str_idx, &pos);
    if (st != XF_SFNT_OK) return st;
    st = xf_cff_index_parse(f, cff_offset, cff_length, pos, &f->cff_global_subrs, &pos);
    if (st != XF_SFNT_OK) return st;

    uint32_t top_off = 0, top_len = 0;
    st = xf_cff_index_item(f, cff_offset, &top_idx, 0u, &top_off, &top_len);
    if (st != XF_SFNT_OK) return st;
    if (top_len == 0u) return XF_SFNT_ERR_CORRUPT;
    uint8_t *top_buf = xf_face_alloc(f, top_len);
    if (!top_buf) return XF_SFNT_ERR_NOMEM;
    st = xf_read_exact(f, (uint64_t)cff_offset + top_off, top_buf, top_len);
    if (st != XF_SFNT_OK) { xf_face_free(f, top_buf); return st; }

    XF_CffDictValues top = {
        .charset_off = 0, .charstrings_off = -1, .private_size = 0, .private_off = 0,
        .fdarray_off = -1, .fdselect_off = -1, .subrs_off = -1
    };
    st = cff_parse_dict(top_buf, top_len, &top);
    xf_face_free(f, top_buf);
    if (st != XF_SFNT_OK) return st;
    if (top.charstrings_off < 4 || (uint32_t)top.charstrings_off >= cff_length) {
        return XF_SFNT_ERR_CORRUPT;
    }

    st = xf_cff_index_parse(f, cff_offset, cff_length, (uint32_t)top.charstrings_off,
                            &f->cff_charstrings, NULL);
    if (st != XF_SFNT_OK) return st;
    if (f->cff_charstrings.count == 0u) return XF_SFNT_ERR_CORRUPT;

    if (raw_cff) {
        uint16_t upem = 1000u;
        if (top.has_font_matrix && top.font_matrix_0 > 1e-6) {
            long calc = lround(1.0 / top.font_matrix_0);
            if (calc >= 16 && calc <= 16384) upem = (uint16_t)calc;
        }
        f->info.units_per_em = upem;
        f->info.num_glyphs = f->cff_charstrings.count;
        if (top.has_bbox) {
            f->info.bbox_xmin = top.bbox[0];
            f->info.bbox_ymin = top.bbox[1];
            f->info.bbox_xmax = top.bbox[2];
            f->info.bbox_ymax = top.bbox[3];
        } else {
            f->info.bbox_xmin = -200;
            f->info.bbox_ymin = -200;
            f->info.bbox_xmax = (int16_t)upem;
            f->info.bbox_ymax = (int16_t)upem;
        }
        f->info.ascender  = f->info.bbox_ymax > 0 ? f->info.bbox_ymax : (int16_t)(upem * 4 / 5);
        f->info.descender = f->info.bbox_ymin < 0 ? f->info.bbox_ymin : -(int16_t)(upem / 5);
        f->info.height    = (int16_t)(f->info.ascender - f->info.descender);
        f->info.max_advance_width = upem;
    }

    if (top.charset_off > 0 && (uint32_t)top.charset_off < cff_length) {
        f->cff_charset_off = (uint32_t)top.charset_off;
    }
    st = cff_parse_private(f, top.private_off, top.private_size, &f->cff_top_fd);
    if (st != XF_SFNT_OK) return st;

    f->cff_is_cid = top.is_cid;
    if (top.fdarray_off >= 4 && top.fdselect_off >= 4 &&
        (uint32_t)top.fdarray_off < cff_length && (uint32_t)top.fdselect_off < cff_length) {
        XF_CffIndex fda_idx;
        st = xf_cff_index_parse(f, cff_offset, cff_length, (uint32_t)top.fdarray_off, &fda_idx, NULL);
        if (st != XF_SFNT_OK) return st;
        if (fda_idx.count > 0u && fda_idx.count <= 256u) {
            f->cff_fd_array = xf_face_alloc(f, (size_t)fda_idx.count * sizeof(XF_CffFontDict));
            if (!f->cff_fd_array) return XF_SFNT_ERR_NOMEM;
            memset(f->cff_fd_array, 0, (size_t)fda_idx.count * sizeof(XF_CffFontDict));
            f->cff_fd_count = (uint16_t)fda_idx.count;
            f->cff_fdselect_off = (uint32_t)top.fdselect_off;
            for (uint16_t i = 0; i < f->cff_fd_count; ++i) {
                uint32_t fdo = 0, fdl = 0;
                st = xf_cff_index_item(f, cff_offset, &fda_idx, i, &fdo, &fdl);
                if (st != XF_SFNT_OK) return st;
                if (!fdl) continue;
                uint8_t *fdb = xf_face_alloc(f, fdl);
                if (!fdb) return XF_SFNT_ERR_NOMEM;
                st = xf_read_exact(f, (uint64_t)cff_offset + fdo, fdb, fdl);
                if (st != XF_SFNT_OK) { xf_face_free(f, fdb); return st; }
                XF_CffDictValues fdv = { .subrs_off = -1 };
                st = cff_parse_dict(fdb, fdl, &fdv);
                xf_face_free(f, fdb);
                if (st != XF_SFNT_OK) return st;
                st = cff_parse_private(f, fdv.private_off, fdv.private_size, &f->cff_fd_array[i]);
                if (st != XF_SFNT_OK) return st;
            }
        }
    }
    return XF_SFNT_OK;
}

/* Map CFF Standard String SIDs 1..95 to printable ASCII 0x20..0x7E for standalone raw CFF fonts. */
XF_SfntStatus xf_cff_build_raw_cmap(XF_SfntFace *f) {
    for (size_t i = 0; i < 128u; ++i) f->raw_cff_ascii_gid[i] = 0;
    if (!f->cff_charset_off || f->info.num_glyphs <= 1u) {
        /* Predefined ISOAdobe charset (offset == 0): SID == GID for GID 1..228. */
        for (uint32_t gid = 1; gid < f->info.num_glyphs && gid <= 95u; ++gid) {
            uint32_t cp = gid + 31u;
            if (cp < 128u) f->raw_cff_ascii_gid[cp] = (int32_t)gid;
        }
        return XF_SFNT_OK;
    }
    uint8_t fmt = 0;
    XF_SfntStatus st = xf_read_exact(f, (uint64_t)f->cff_offset + f->cff_charset_off, &fmt, 1u);
    if (st != XF_SFNT_OK) return st;
    uint32_t pos = f->cff_charset_off + 1u;
    if (fmt == 0u) {
        uint32_t n = f->info.num_glyphs - 1u;
        if ((uint64_t)pos + (uint64_t)n * 2u > f->cff_length) return XF_SFNT_ERR_CORRUPT;
        for (uint32_t i = 0; i < n; ++i) {
            uint8_t b[2];
            st = xf_read_exact(f, (uint64_t)f->cff_offset + pos + i * 2u, b, 2u);
            if (st != XF_SFNT_OK) return st;
            uint16_t sid = read16(b);
            if (sid >= 1u && sid <= 95u) {
                uint32_t cp = (uint32_t)sid + 31u;
                if (cp < 128u && !f->raw_cff_ascii_gid[cp]) f->raw_cff_ascii_gid[cp] = (int32_t)(i + 1u);
            }
        }
    } else if (fmt == 1u || fmt == 2u) {
        uint32_t gid = 1u;
        while (gid < f->info.num_glyphs) {
            uint32_t rec_sz = (fmt == 1u) ? 3u : 4u;
            if ((uint64_t)pos + rec_sz > f->cff_length) break;
            uint8_t b[4];
            st = xf_read_exact(f, (uint64_t)f->cff_offset + pos, b, rec_sz);
            if (st != XF_SFNT_OK) return st;
            pos += rec_sz;
            uint16_t first_sid = read16(b);
            uint32_t n_left = (fmt == 1u) ? b[2] : read16(b + 2);
            for (uint32_t k = 0; k <= n_left && gid < f->info.num_glyphs; ++k, ++gid) {
                uint32_t sid = (uint32_t)first_sid + k;
                if (sid >= 1u && sid <= 95u) {
                    uint32_t cp = sid + 31u;
                    if (cp < 128u && !f->raw_cff_ascii_gid[cp]) f->raw_cff_ascii_gid[cp] = (int32_t)gid;
                }
            }
        }
    }
    return XF_SFNT_OK;
}

static XF_SfntStatus cff_select_fd(XF_SfntFace *f, uint32_t gid, const XF_CffFontDict **out_fd) {
    if (!f->cff_fd_array || !f->cff_fd_count || !f->cff_fdselect_off) {
        *out_fd = &f->cff_top_fd;
        return XF_SFNT_OK;
    }
    uint8_t fmt = 0;
    XF_SfntStatus st = xf_read_exact(f, (uint64_t)f->cff_offset + f->cff_fdselect_off, &fmt, 1u);
    if (st != XF_SFNT_OK) return st;
    uint8_t fd_idx = 0;
    if (fmt == 0u) {
        uint64_t pos = (uint64_t)f->cff_fdselect_off + 1u + gid;
        if (pos + 1u > f->cff_length) return XF_SFNT_ERR_CORRUPT;
        st = xf_read_exact(f, (uint64_t)f->cff_offset + pos, &fd_idx, 1u);
        if (st != XF_SFNT_OK) return st;
    } else if (fmt == 3u) {
        uint8_t nh[2];
        if ((uint64_t)f->cff_fdselect_off + 5u > f->cff_length) return XF_SFNT_ERR_CORRUPT;
        st = xf_read_exact(f, (uint64_t)f->cff_offset + f->cff_fdselect_off + 1u, nh, 2u);
        if (st != XF_SFNT_OK) return st;
        uint16_t n_ranges = read16(nh);
        if (!n_ranges) return XF_SFNT_ERR_CORRUPT;
        uint64_t rbase = (uint64_t)f->cff_fdselect_off + 3u;
        if (rbase + (uint64_t)n_ranges * 3u + 2u > f->cff_length) return XF_SFNT_ERR_CORRUPT;
        /* Binary search 3-byte range3 records { uint16 first, uint8 fd } + uint16 sentinel. */
        uint16_t lo = 0, hi = n_ranges;
        bool found = false;
        while (lo < hi) {
            uint16_t mid = (uint16_t)(lo + (hi - lo) / 2u);
            uint8_t rec[5];
            st = xf_read_exact(f, (uint64_t)f->cff_offset + rbase + (uint64_t)mid * 3u, rec, 5u);
            if (st != XF_SFNT_OK) return st;
            uint16_t first = read16(rec);
            uint16_t next_first = read16(rec + 3u);
            if (gid < first) hi = mid;
            else if (gid >= next_first) lo = (uint16_t)(mid + 1u);
            else { fd_idx = rec[2]; found = true; break; }
        }
        if (!found) return XF_SFNT_ERR_CORRUPT;
    } else {
        return XF_SFNT_ERR_UNSUPPORTED;
    }
    if (fd_idx >= f->cff_fd_count) return XF_SFNT_ERR_CORRUPT;
    *out_fd = &f->cff_fd_array[fd_idx];
    return XF_SFNT_OK;
}

enum { CFF_MAX_CALL_DEPTH = 10, CFF_STACK_MAX = 48 };

typedef struct {
    uint8_t *buf;
    uint32_t len;
    uint32_t ip;
} XF_CffFrame;

XF_SfntStatus xf_cff_load_outline(XF_SfntFace *f, uint32_t gid, XF_SfntOutline *out,
                                  int32_t *out_width_fu, bool width_only) {
    if (out) *out = (XF_SfntOutline){0};
    if (gid >= f->cff_charstrings.count) return XF_SFNT_ERR_INVALID;

    const XF_CffFontDict *fd = NULL;
    XF_SfntStatus st = cff_select_fd(f, gid, &fd);
    if (st != XF_SFNT_OK) return st;

    uint32_t cs_off = 0, cs_len = 0;
    st = xf_cff_index_item(f, f->cff_offset, &f->cff_charstrings, gid, &cs_off, &cs_len);
    if (st != XF_SFNT_OK) return st;
    if (cs_len == 0u) return XF_SFNT_ERR_CORRUPT;

    XF_CffFrame frames[CFF_MAX_CALL_DEPTH + 1];
    memset(frames, 0, sizeof(frames));
    frames[0].buf = xf_face_alloc(f, cs_len);
    if (!frames[0].buf) return XF_SFNT_ERR_NOMEM;
    frames[0].len = cs_len;
    st = xf_read_exact(f, (uint64_t)f->cff_offset + cs_off, frames[0].buf, cs_len);
    if (st != XF_SFNT_OK) { xf_face_free(f, frames[0].buf); return st; }

    int depth = 0;
    float stack[CFF_STACK_MAX];
    float trans[32] = {0};
    int sp = 0;
    int num_stems = 0;
    bool seen_width = false;
    int32_t width_fu = fd->default_width_x;
    float cx = 0.0f, cy = 0.0f;
    bool open_subpath = false;
    bool finished = false;

    int32_t local_bias  = fd->has_local_subrs ? cff_subr_bias(fd->local_subrs.count) : 0;
    int32_t global_bias = cff_subr_bias(f->cff_global_subrs.count);

    while (!finished && st == XF_SFNT_OK) {
        XF_CffFrame *fr = &frames[depth];
        if (fr->ip >= fr->len) {
            st = XF_SFNT_ERR_CORRUPT;
            break;
        }
        uint8_t b0 = fr->buf[fr->ip++];
        if (b0 == 28u) {
            if (fr->ip + 2u > fr->len || sp >= CFF_STACK_MAX) { st = XF_SFNT_ERR_CORRUPT; break; }
            stack[sp++] = (float)read_i16(fr->buf + fr->ip);
            fr->ip += 2u;
            continue;
        }
        if (b0 == 255u) {
            if (fr->ip + 4u > fr->len || sp >= CFF_STACK_MAX) { st = XF_SFNT_ERR_CORRUPT; break; }
            stack[sp++] = (float)read_i32(fr->buf + fr->ip) / 65536.0f;
            fr->ip += 4u;
            continue;
        }
        if (b0 >= 32u && b0 <= 246u) {
            if (sp >= CFF_STACK_MAX) { st = XF_SFNT_ERR_CORRUPT; break; }
            stack[sp++] = (float)((int)b0 - 139);
            continue;
        }
        if (b0 >= 247u && b0 <= 250u) {
            if (fr->ip >= fr->len || sp >= CFF_STACK_MAX) { st = XF_SFNT_ERR_CORRUPT; break; }
            stack[sp++] = (float)(((int)b0 - 247) * 256 + (int)fr->buf[fr->ip++] + 108);
            continue;
        }
        if (b0 >= 251u && b0 <= 254u) {
            if (fr->ip >= fr->len || sp >= CFF_STACK_MAX) { st = XF_SFNT_ERR_CORRUPT; break; }
            stack[sp++] = (float)(-((int)b0 - 251) * 256 - (int)fr->buf[fr->ip++] - 108);
            continue;
        }

        switch (b0) {
            case 1u:  /* hstem */
            case 3u:  /* vstem */
            case 18u: /* hstemhm */
            case 23u: /* vstemhm */
                if (!seen_width) {
                    if (sp & 1) width_fu = fd->nominal_width_x + (int32_t)lroundf(stack[0]);
                    seen_width = true;
                    if (width_only) { finished = true; break; }
                }
                num_stems += sp / 2;
                sp = 0;
                break;

            case 19u: /* hintmask */
            case 20u: /* cntrmask */ {
                if (!seen_width) {
                    if (sp & 1) width_fu = fd->nominal_width_x + (int32_t)lroundf(stack[0]);
                    seen_width = true;
                    if (width_only) { finished = true; break; }
                }
                if (sp > 0) { num_stems += sp / 2; sp = 0; }
                uint32_t mask_bytes = (uint32_t)(num_stems + 7) / 8u;
                if (fr->ip + mask_bytes > fr->len) { st = XF_SFNT_ERR_CORRUPT; break; }
                fr->ip += mask_bytes;
                break;
            }

            case 21u: /* rmoveto */
                if (!seen_width) {
                    if (sp > 2) width_fu = fd->nominal_width_x + (int32_t)lroundf(stack[0]);
                    seen_width = true;
                    if (width_only) { finished = true; break; }
                }
                if (sp < 2) { st = XF_SFNT_ERR_CORRUPT; break; }
                if (open_subpath && out) st = xf_outline_push(f, out, XF_PATH_CLOSE, 0, 0, 0, 0, 0, 0);
                cx += stack[sp - 2];
                cy += stack[sp - 1];
                if (st == XF_SFNT_OK && out) st = xf_outline_push(f, out, XF_PATH_MOVE, cx, cy, 0, 0, 0, 0);
                open_subpath = true;
                sp = 0;
                break;

            case 22u: /* hmoveto */
            case 4u:  /* vmoveto */
                if (!seen_width) {
                    if (sp > 1) width_fu = fd->nominal_width_x + (int32_t)lroundf(stack[0]);
                    seen_width = true;
                    if (width_only) { finished = true; break; }
                }
                if (sp < 1) { st = XF_SFNT_ERR_CORRUPT; break; }
                if (open_subpath && out) st = xf_outline_push(f, out, XF_PATH_CLOSE, 0, 0, 0, 0, 0, 0);
                if (b0 == 22u) cx += stack[sp - 1];
                else cy += stack[sp - 1];
                if (st == XF_SFNT_OK && out) st = xf_outline_push(f, out, XF_PATH_MOVE, cx, cy, 0, 0, 0, 0);
                open_subpath = true;
                sp = 0;
                break;

            case 5u: /* rlineto */
                if (sp < 2 || (sp & 1)) { st = XF_SFNT_ERR_CORRUPT; break; }
                for (int i = 0; i + 1 < sp && st == XF_SFNT_OK; i += 2) {
                    cx += stack[i];
                    cy += stack[i + 1];
                    if (out) st = xf_outline_push(f, out, XF_PATH_LINE, cx, cy, 0, 0, 0, 0);
                }
                sp = 0;
                break;

            case 6u: /* hlineto */
            case 7u: /* vlineto */ {
                if (sp < 1) { st = XF_SFNT_ERR_CORRUPT; break; }
                bool horiz = (b0 == 6u);
                for (int i = 0; i < sp && st == XF_SFNT_OK; ++i) {
                    if (horiz) cx += stack[i];
                    else cy += stack[i];
                    horiz = !horiz;
                    if (out) st = xf_outline_push(f, out, XF_PATH_LINE, cx, cy, 0, 0, 0, 0);
                }
                sp = 0;
                break;
            }

            case 8u: /* rrcurveto */
                if (sp < 6 || (sp % 6) != 0) { st = XF_SFNT_ERR_CORRUPT; break; }
                for (int i = 0; i + 5 < sp && st == XF_SFNT_OK; i += 6) {
                    float x1 = cx + stack[i],     y1 = cy + stack[i + 1];
                    float x2 = x1 + stack[i + 2], y2 = y1 + stack[i + 3];
                    cx = x2 + stack[i + 4];       cy = y2 + stack[i + 5];
                    if (out) st = xf_outline_push(f, out, XF_PATH_CUBIC, x1, y1, x2, y2, cx, cy);
                }
                sp = 0;
                break;

            case 24u: /* rcurveline */
                if (sp < 8 || ((sp - 2) % 6) != 0) { st = XF_SFNT_ERR_CORRUPT; break; }
                for (int i = 0; i + 5 < sp - 2 && st == XF_SFNT_OK; i += 6) {
                    float x1 = cx + stack[i],     y1 = cy + stack[i + 1];
                    float x2 = x1 + stack[i + 2], y2 = y1 + stack[i + 3];
                    cx = x2 + stack[i + 4];       cy = y2 + stack[i + 5];
                    if (out) st = xf_outline_push(f, out, XF_PATH_CUBIC, x1, y1, x2, y2, cx, cy);
                }
                cx += stack[sp - 2]; cy += stack[sp - 1];
                if (st == XF_SFNT_OK && out) st = xf_outline_push(f, out, XF_PATH_LINE, cx, cy, 0, 0, 0, 0);
                sp = 0;
                break;

            case 25u: /* rlinecurve */
                if (sp < 8 || ((sp - 6) & 1) != 0) { st = XF_SFNT_ERR_CORRUPT; break; }
                for (int i = 0; i + 1 < sp - 6 && st == XF_SFNT_OK; i += 2) {
                    cx += stack[i]; cy += stack[i + 1];
                    if (out) st = xf_outline_push(f, out, XF_PATH_LINE, cx, cy, 0, 0, 0, 0);
                }
                if (st == XF_SFNT_OK) {
                    int b = sp - 6;
                    float x1 = cx + stack[b],     y1 = cy + stack[b + 1];
                    float x2 = x1 + stack[b + 2], y2 = y1 + stack[b + 3];
                    cx = x2 + stack[b + 4];       cy = y2 + stack[b + 5];
                    if (out) st = xf_outline_push(f, out, XF_PATH_CUBIC, x1, y1, x2, y2, cx, cy);
                }
                sp = 0;
                break;

            case 26u: /* vvcurveto */ {
                int idx = 0;
                if (sp < 4 || ((sp & 3) != 0 && (sp & 3) != 1)) { st = XF_SFNT_ERR_CORRUPT; break; }
                float dx1 = 0.0f;
                if (sp & 1) dx1 = stack[idx++];
                while (idx + 3 < sp && st == XF_SFNT_OK) {
                    float x1 = cx + dx1,          y1 = cy + stack[idx];
                    float x2 = x1 + stack[idx+1], y2 = y1 + stack[idx+2];
                    cx = x2;                      cy = y2 + stack[idx+3];
                    dx1 = 0.0f;
                    idx += 4;
                    if (out) st = xf_outline_push(f, out, XF_PATH_CUBIC, x1, y1, x2, y2, cx, cy);
                }
                sp = 0;
                break;
            }

            case 27u: /* hhcurveto */ {
                int idx = 0;
                if (sp < 4 || ((sp & 3) != 0 && (sp & 3) != 1)) { st = XF_SFNT_ERR_CORRUPT; break; }
                float dy1 = 0.0f;
                if (sp & 1) dy1 = stack[idx++];
                while (idx + 3 < sp && st == XF_SFNT_OK) {
                    float x1 = cx + stack[idx],   y1 = cy + dy1;
                    float x2 = x1 + stack[idx+1], y2 = y1 + stack[idx+2];
                    cx = x2 + stack[idx+3];       cy = y2;
                    dy1 = 0.0f;
                    idx += 4;
                    if (out) st = xf_outline_push(f, out, XF_PATH_CUBIC, x1, y1, x2, y2, cx, cy);
                }
                sp = 0;
                break;
            }

            case 30u: /* vhcurveto */
            case 31u: /* hvcurveto */ {
                if (sp < 4 || ((sp & 3) != 0 && (sp & 3) != 1)) { st = XF_SFNT_ERR_CORRUPT; break; }
                bool vert = (b0 == 30u);
                int idx = 0;
                while (idx + 3 < sp && st == XF_SFNT_OK) {
                    bool last = (idx + 5 == sp);
                    float extra = last ? stack[idx + 4] : 0.0f;
                    float x1, y1, x2, y2;
                    if (vert) {
                        x1 = cx;                y1 = cy + stack[idx];
                        x2 = x1 + stack[idx+1]; y2 = y1 + stack[idx+2];
                        cx = x2 + stack[idx+3]; cy = y2 + extra;
                    } else {
                        x1 = cx + stack[idx];   y1 = cy;
                        x2 = x1 + stack[idx+1]; y2 = y1 + stack[idx+2];
                        cx = x2 + extra;        cy = y2 + stack[idx+3];
                    }
                    vert = !vert;
                    idx += last ? 5 : 4;
                    if (out) st = xf_outline_push(f, out, XF_PATH_CUBIC, x1, y1, x2, y2, cx, cy);
                }
                sp = 0;
                break;
            }

            case 10u: /* callsubr */
            case 29u: /* callgsubr */ {
                if (sp < 1 || depth >= CFF_MAX_CALL_DEPTH) { st = XF_SFNT_ERR_CORRUPT; break; }
                int32_t raw_idx = (int32_t)lroundf(stack[--sp]);
                const XF_CffIndex *sub_idx = NULL;
                int32_t sub_num = 0;
                if (b0 == 10u) {
                    if (!fd->has_local_subrs) { st = XF_SFNT_ERR_CORRUPT; break; }
                    sub_idx = &fd->local_subrs;
                    sub_num = raw_idx + local_bias;
                } else {
                    sub_idx = &f->cff_global_subrs;
                    sub_num = raw_idx + global_bias;
                }
                if (sub_num < 0 || (uint32_t)sub_num >= sub_idx->count) {
                    st = XF_SFNT_ERR_CORRUPT;
                    break;
                }
                uint32_t soff = 0, slen = 0;
                st = xf_cff_index_item(f, f->cff_offset, sub_idx, (uint32_t)sub_num, &soff, &slen);
                if (st != XF_SFNT_OK) break;
                if (slen == 0u) {
                    /* Empty subroutine (e.g. valid.cff glyph 'C' calling empty local[3]):
                     * CFF spec requires a `return` inside non-terminating subrs, UNLESS
                     * Wait: look at make_cff_stream_fixtures.py! `locals_[3] = b''`!
                     * An empty 0-byte subroutine in FreeType immediately returns to caller! */
                    break;
                }
                uint8_t *sbuf = xf_face_alloc(f, slen);
                if (!sbuf) { st = XF_SFNT_ERR_NOMEM; break; }
                st = xf_read_exact(f, (uint64_t)f->cff_offset + soff, sbuf, slen);
                if (st != XF_SFNT_OK) { xf_face_free(f, sbuf); break; }
                ++depth;
                frames[depth] = (XF_CffFrame){ .buf = sbuf, .len = slen, .ip = 0u };
                break;
            }

            case 11u: /* return */
                if (depth <= 0) { st = XF_SFNT_ERR_CORRUPT; break; }
                xf_face_free(f, frames[depth].buf);
                frames[depth] = (XF_CffFrame){0};
                --depth;
                break;

            case 14u: /* endchar */
                if (!seen_width) {
                    if (sp >= 1) width_fu = fd->nominal_width_x + (int32_t)lroundf(stack[0]);
                    seen_width = true;
                }
                if (open_subpath && out) {
                    st = xf_outline_push(f, out, XF_PATH_CLOSE, 0, 0, 0, 0, 0, 0);
                    open_subpath = false;
                }
                sp = 0;
                finished = true;
                break;

            case 12u: { /* two-byte escape */
                if (fr->ip >= fr->len) { st = XF_SFNT_ERR_CORRUPT; break; }
                uint8_t b1 = fr->buf[fr->ip++];
                switch (b1) {
                    case 34u: /* hflex */
                        if (sp < 7) { st = XF_SFNT_ERR_CORRUPT; break; }
                        {
                            float start_y = cy;
                            float x1 = cx + stack[0], y1 = cy;
                            float x2 = x1 + stack[1], y2 = y1 + stack[2];
                            float x3 = x2 + stack[3], y3 = y2;
                            float x4 = x3 + stack[4], y4 = y3;
                            float x5 = x4 + stack[5], y5 = start_y;
                            cx = x5 + stack[6];       cy = start_y;
                            if (out) {
                                st = xf_outline_push(f, out, XF_PATH_CUBIC, x1, y1, x2, y2, x3, y3);
                                if (st == XF_SFNT_OK) st = xf_outline_push(f, out, XF_PATH_CUBIC, x4, y4, x5, y5, cx, cy);
                            }
                            sp = 0;
                        }
                        break;
                    case 35u: /* flex */
                        if (sp < 13) { st = XF_SFNT_ERR_CORRUPT; break; }
                        {
                            float x1 = cx + stack[0], y1 = cy + stack[1];
                            float x2 = x1 + stack[2], y2 = y1 + stack[3];
                            float x3 = x2 + stack[4], y3 = y2 + stack[5];
                            float x4 = x3 + stack[6], y4 = y3 + stack[7];
                            float x5 = x4 + stack[8], y5 = y4 + stack[9];
                            cx = x5 + stack[10];      cy = y5 + stack[11];
                            if (out) {
                                st = xf_outline_push(f, out, XF_PATH_CUBIC, x1, y1, x2, y2, x3, y3);
                                if (st == XF_SFNT_OK) st = xf_outline_push(f, out, XF_PATH_CUBIC, x4, y4, x5, y5, cx, cy);
                            }
                            sp = 0;
                        }
                        break;
                    case 36u: /* hflex1 */
                        if (sp < 9) { st = XF_SFNT_ERR_CORRUPT; break; }
                        {
                            float start_y = cy;
                            float x1 = cx + stack[0], y1 = cy + stack[1];
                            float x2 = x1 + stack[2], y2 = y1 + stack[3];
                            float x3 = x2 + stack[4], y3 = y2;
                            float x4 = x3 + stack[5], y4 = y3;
                            float x5 = x4 + stack[6], y5 = y4 + stack[7];
                            cx = x5 + stack[8];       cy = start_y;
                            if (out) {
                                st = xf_outline_push(f, out, XF_PATH_CUBIC, x1, y1, x2, y2, x3, y3);
                                if (st == XF_SFNT_OK) st = xf_outline_push(f, out, XF_PATH_CUBIC, x4, y4, x5, y5, cx, cy);
                            }
                            sp = 0;
                        }
                        break;
                    case 37u: /* flex1 */
                        if (sp < 11) { st = XF_SFNT_ERR_CORRUPT; break; }
                        {
                            float start_x = cx, start_y = cy;
                            float x1 = cx + stack[0], y1 = cy + stack[1];
                            float x2 = x1 + stack[2], y2 = y1 + stack[3];
                            float x3 = x2 + stack[4], y3 = y2 + stack[5];
                            float x4 = x3 + stack[6], y4 = y3 + stack[7];
                            float x5 = x4 + stack[8], y5 = y4 + stack[9];
                            if (fabsf(x5 - start_x) > fabsf(y5 - start_y)) {
                                cx = x5 + stack[10]; cy = start_y;
                            } else {
                                cx = start_x; cy = y5 + stack[10];
                            }
                            if (out) {
                                st = xf_outline_push(f, out, XF_PATH_CUBIC, x1, y1, x2, y2, x3, y3);
                                if (st == XF_SFNT_OK) st = xf_outline_push(f, out, XF_PATH_CUBIC, x4, y4, x5, y5, cx, cy);
                            }
                            sp = 0;
                        }
                        break;
                    case 3u:  if (sp < 2) st = XF_SFNT_ERR_CORRUPT; else { stack[sp-2] = (stack[sp-2] != 0.0f && stack[sp-1] != 0.0f) ? 1.0f : 0.0f; --sp; } break;
                    case 4u:  if (sp < 2) st = XF_SFNT_ERR_CORRUPT; else { stack[sp-2] = (stack[sp-2] != 0.0f || stack[sp-1] != 0.0f) ? 1.0f : 0.0f; --sp; } break;
                    case 5u:  if (sp < 1) st = XF_SFNT_ERR_CORRUPT; else stack[sp-1] = (stack[sp-1] == 0.0f) ? 1.0f : 0.0f; break;
                    case 9u:  if (sp < 1) st = XF_SFNT_ERR_CORRUPT; else stack[sp-1] = fabsf(stack[sp-1]); break;
                    case 10u: if (sp < 2) st = XF_SFNT_ERR_CORRUPT; else { stack[sp-2] += stack[sp-1]; --sp; } break;
                    case 11u: if (sp < 2) st = XF_SFNT_ERR_CORRUPT; else { stack[sp-2] -= stack[sp-1]; --sp; } break;
                    case 12u: if (sp < 2 || stack[sp-1] == 0.0f) st = XF_SFNT_ERR_CORRUPT; else { stack[sp-2] /= stack[sp-1]; --sp; } break;
                    case 14u: if (sp < 1) st = XF_SFNT_ERR_CORRUPT; else stack[sp-1] = -stack[sp-1]; break;
                    case 15u: if (sp < 2) st = XF_SFNT_ERR_CORRUPT; else { stack[sp-2] = (stack[sp-2] == stack[sp-1]) ? 1.0f : 0.0f; --sp; } break;
                    case 18u: if (sp < 1) st = XF_SFNT_ERR_CORRUPT; else --sp; break;
                    case 20u: if (sp < 2) st = XF_SFNT_ERR_CORRUPT; else { int ti = (int)stack[--sp]; float tv = stack[--sp]; if (ti >= 0 && ti < 32) trans[ti] = tv; else st = XF_SFNT_ERR_CORRUPT; } break;
                    case 21u: if (sp < 1) st = XF_SFNT_ERR_CORRUPT; else { int ti = (int)stack[sp-1]; if (ti >= 0 && ti < 32) stack[sp-1] = trans[ti]; else st = XF_SFNT_ERR_CORRUPT; } break;
                    case 22u: if (sp < 4) st = XF_SFNT_ERR_CORRUPT; else { stack[sp-4] = (stack[sp-2] <= stack[sp-1]) ? stack[sp-4] : stack[sp-3]; sp -= 3; } break;
                    case 23u: if (sp >= CFF_STACK_MAX) st = XF_SFNT_ERR_CORRUPT; else stack[sp++] = 0.5f; break;
                    case 24u: if (sp < 2) st = XF_SFNT_ERR_CORRUPT; else { stack[sp-2] *= stack[sp-1]; --sp; } break;
                    case 26u: if (sp < 1 || stack[sp-1] < 0.0f) st = XF_SFNT_ERR_CORRUPT; else stack[sp-1] = sqrtf(stack[sp-1]); break;
                    case 27u: if (sp < 1 || sp >= CFF_STACK_MAX) st = XF_SFNT_ERR_CORRUPT; else { stack[sp] = stack[sp-1]; ++sp; } break;
                    case 28u: if (sp < 2) st = XF_SFNT_ERR_CORRUPT; else { float tmp = stack[sp-1]; stack[sp-1] = stack[sp-2]; stack[sp-2] = tmp; } break;
                    case 29u: if (sp < 1) st = XF_SFNT_ERR_CORRUPT; else { int k = (int)stack[sp-1]; if (k < 0) k = 0; if (sp - 2 - k < 0) st = XF_SFNT_ERR_CORRUPT; else stack[sp-1] = stack[sp - 2 - k]; } break;
                    case 30u: {
                        if (sp < 2) { st = XF_SFNT_ERR_CORRUPT; break; }
                        int j = (int)stack[--sp];
                        int n = (int)stack[--sp];
                        if (n < 0 || n > sp) { st = XF_SFNT_ERR_CORRUPT; break; }
                        if (n > 0) {
                            int shift = ((j % n) + n) % n;
                            float tmp[CFF_STACK_MAX];
                            for (int i = 0; i < n; ++i) tmp[(i + shift) % n] = stack[sp - n + i];
                            for (int i = 0; i < n; ++i) stack[sp - n + i] = tmp[i];
                        }
                        break;
                    }
                    default:
                        st = XF_SFNT_ERR_CORRUPT;
                        break;
                }
                break;
            }

            default:
                st = XF_SFNT_ERR_CORRUPT;
                break;
        }
    }

    for (int d = 0; d <= CFF_MAX_CALL_DEPTH; ++d) {
        if (frames[d].buf) xf_face_free(f, frames[d].buf);
    }
    if (st != XF_SFNT_OK) {
        if (out) xf_sfnt_free_outline(f, out);
        return st;
    }
    if (out_width_fu) *out_width_fu = width_fu;
    if (out) xf_outline_compute_bounds(out);
    return XF_SFNT_OK;
}
