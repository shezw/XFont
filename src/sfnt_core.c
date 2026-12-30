/* XFont | X F O N T | 2026-12-30
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "sfnt_internal.h"
#include "xfont_source.h"
#include <math.h>
#ifndef XFONT_NO_STDLIB_ALLOC
#include <stdlib.h>
#endif

void *xf_alloc(const XF_SfntAlloc *a, size_t bytes) {
    if (bytes == 0u) bytes = 1u;
    if (a && a->alloc) return a->alloc(a->user, bytes);
#ifndef XFONT_NO_STDLIB_ALLOC
    return malloc(bytes);
#else
    return NULL;
#endif
}

void *xf_realloc(const XF_SfntAlloc *a, void *ptr, size_t old_bytes, size_t new_bytes) {
    if (new_bytes == 0u) {
        xf_free(a, ptr);
        return NULL;
    }
    if (a && a->alloc) {
        if (a->realloc_fn) return a->realloc_fn(a->user, ptr, old_bytes, new_bytes);
        void *np = a->alloc(a->user, new_bytes);
        if (!np) return NULL;
        if (ptr && old_bytes) {
            size_t copy = old_bytes < new_bytes ? old_bytes : new_bytes;
            memcpy(np, ptr, copy);
        }
        if (ptr && a->free_fn) a->free_fn(a->user, ptr);
        return np;
    }
#ifndef XFONT_NO_STDLIB_ALLOC
    (void)old_bytes;
    return realloc(ptr, new_bytes);
#else
    (void)ptr;
    (void)old_bytes;
    return NULL;
#endif
}

void xf_free(const XF_SfntAlloc *a, void *ptr) {
    if (!ptr) return;
    if (a && a->free_fn) {
        a->free_fn(a->user, ptr);
        return;
    }
#ifndef XFONT_NO_STDLIB_ALLOC
    if (!a || !a->alloc) free(ptr);
#endif
}

XF_SfntStatus xf_read_exact(XF_SfntFace *f, uint64_t offset, void *dst, size_t count) {
    if (f->owned_sfnt) {
        if (offset > f->owned_sfnt_size || count > f->owned_sfnt_size - (size_t)offset) {
            return XF_SFNT_ERR_CORRUPT;
        }
        if (count) memcpy(dst, f->owned_sfnt + (size_t)offset, count);
        return XF_SFNT_OK;
    }
    if (f->stream.memory) {
        if (offset > f->stream.size || count > f->stream.size - offset) {
            return XF_SFNT_ERR_CORRUPT;
        }
        if (count) memcpy(dst, f->stream.memory + (size_t)offset, count);
        return XF_SFNT_OK;
    }
    if (!f->stream.read_at) return XF_SFNT_ERR_INVALID;
    if (offset > f->stream.size || count > f->stream.size - offset) {
        return XF_SFNT_ERR_CORRUPT;
    }
    if (!count) return XF_SFNT_OK;
    size_t got = 0;
    XF_SfntStatus st = f->stream.read_at(f->stream.user, offset, dst, count, &got);
    if (st != XF_SFNT_OK) return st;
    return (got == count) ? XF_SFNT_OK : XF_SFNT_ERR_CORRUPT;
}

const XF_SfntTableEntry *xf_find_table(const XF_SfntFace *f, uint32_t tag) {
    for (uint16_t i = 0; i < f->num_tables; ++i) {
        if (f->tables[i].tag == tag) return &f->tables[i];
    }
    return NULL;
}

XF_SfntStatus xf_load_table(XF_SfntFace *f, uint32_t tag, uint8_t **out_data, uint32_t *out_len) {
    *out_data = NULL;
    *out_len = 0;
    const XF_SfntTableEntry *e = xf_find_table(f, tag);
    if (!e || e->length == 0u) return XF_SFNT_ERR_NOT_FOUND;
    uint8_t *buf = xf_face_alloc(f, e->length);
    if (!buf) return XF_SFNT_ERR_NOMEM;
    XF_SfntStatus st = xf_read_exact(f, e->offset, buf, e->length);
    if (st != XF_SFNT_OK) {
        xf_face_free(f, buf);
        return st;
    }
    *out_data = buf;
    *out_len = e->length;
    return XF_SFNT_OK;
}

XF_SfntStatus xf_load_table_view(XF_SfntFace *f, uint32_t tag,
                                 const uint8_t **out_data, uint32_t *out_len, bool *out_owned) {
    *out_data = NULL;
    *out_len = 0;
    *out_owned = false;
    const XF_SfntTableEntry *e = xf_find_table(f, tag);
    if (!e || e->length == 0u) return XF_SFNT_ERR_NOT_FOUND;
    const uint8_t *mem = f->owned_sfnt ? f->owned_sfnt : f->stream.memory;
    if (mem) {
        uint64_t mem_sz = f->owned_sfnt ? (uint64_t)f->owned_sfnt_size : f->stream.size;
        if ((uint64_t)e->offset > mem_sz || (uint64_t)e->length > mem_sz - (uint64_t)e->offset) {
            return XF_SFNT_ERR_CORRUPT;
        }
        *out_data = mem + e->offset;
        *out_len = e->length;
        *out_owned = false;
        return XF_SFNT_OK;
    }
    uint8_t *buf = NULL;
    uint32_t len = 0;
    XF_SfntStatus st = xf_load_table(f, tag, &buf, &len);
    if (st != XF_SFNT_OK) return st;
    *out_data = buf;
    *out_len = len;
    *out_owned = true;
    return XF_SFNT_OK;
}

int32_t xf_scale_fu_to_26_6(int32_t val_fu, int32_t size_26_6, uint16_t upem) {
    if (!upem || !val_fu || size_26_6 <= 0) return 0;
    int64_t num = (int64_t)val_fu * (int64_t)size_26_6;
    if (num >= 0) return (int32_t)((num + (int64_t)(upem / 2u)) / (int64_t)upem);
    return -(int32_t)(((-num) + (int64_t)(upem / 2u)) / (int64_t)upem);
}

XF_SfntStatus xf_outline_push(XF_SfntFace *f, XF_SfntOutline *o, XF_PathVerb verb,
                              float p0, float p1, float p2, float p3, float p4, float p5) {
    size_t cap = o->capacity & ~XF_OUTLINE_STACK_BIT;
    bool on_stack = (o->capacity & XF_OUTLINE_STACK_BIT) != 0u;
    if (o->count == cap) {
        size_t next = cap ? cap * 2u : 32u;
        if (next > ((SIZE_MAX >> 1) / sizeof(XF_OutlineOp))) return XF_SFNT_ERR_LIMIT;
        XF_OutlineOp *grown;
        if (on_stack) {
            grown = xf_face_alloc(f, next * sizeof(XF_OutlineOp));
            if (!grown) return XF_SFNT_ERR_NOMEM;
            if (o->count > 0u) memcpy(grown, o->ops, o->count * sizeof(XF_OutlineOp));
        } else {
            grown = xf_face_realloc(f, o->ops,
                                    cap * sizeof(XF_OutlineOp),
                                    next * sizeof(XF_OutlineOp));
            if (!grown) return XF_SFNT_ERR_NOMEM;
        }
        o->ops = grown;
        o->capacity = next;
    }
    o->ops[o->count++] = (XF_OutlineOp){
        .verb = (uint8_t)verb,
        .pts = { p0, p1, p2, p3, p4, p5 }
    };
    return XF_SFNT_OK;
}

static void include_pt(XF_SfntOutline *o, float x, float y) {
    if (!o->has_bounds) {
        o->xmin = o->xmax = x;
        o->ymin = o->ymax = y;
        o->has_bounds = true;
    } else {
        if (x < o->xmin) o->xmin = x;
        if (x > o->xmax) o->xmax = x;
        if (y < o->ymin) o->ymin = y;
        if (y > o->ymax) o->ymax = y;
    }
}

void xf_outline_compute_bounds(XF_SfntOutline *o) {
    o->has_bounds = false;
    o->xmin = o->ymin = o->xmax = o->ymax = 0.0f;
    float cx = 0.0f, cy = 0.0f;
    bool have_cur = false;
    for (size_t i = 0; i < o->count; ++i) {
        const XF_OutlineOp *op = &o->ops[i];
        switch ((XF_PathVerb)op->verb) {
            case XF_PATH_MOVE:
                cx = op->pts[0]; cy = op->pts[1];
                have_cur = true;
                break;
            case XF_PATH_LINE:
                if (have_cur) include_pt(o, cx, cy);
                cx = op->pts[0]; cy = op->pts[1];
                include_pt(o, cx, cy);
                have_cur = true;
                break;
            case XF_PATH_QUAD: {
                if (have_cur) {
                    include_pt(o, cx, cy);
                    /* Check exact quadratic extrema t = (p0 - p1) / (p0 - 2*p1 + p2). */
                    float x0 = cx, x1 = op->pts[0], x2 = op->pts[2];
                    float dx_d = x0 - 2.0f * x1 + x2;
                    if (fabsf(dx_d) > 1e-5f) {
                        float tx = (x0 - x1) / dx_d;
                        if (tx > 0.0f && tx < 1.0f) {
                            float u = 1.0f - tx;
                            float ex = u * u * x0 + 2.0f * u * tx * x1 + tx * tx * x2;
                            include_pt(o, ex, cy);
                        }
                    }
                    float y0 = cy, y1 = op->pts[1], y2 = op->pts[3];
                    float dy_d = y0 - 2.0f * y1 + y2;
                    if (fabsf(dy_d) > 1e-5f) {
                        float ty = (y0 - y1) / dy_d;
                        if (ty > 0.0f && ty < 1.0f) {
                            float u = 1.0f - ty;
                            float ey = u * u * y0 + 2.0f * u * ty * y1 + ty * ty * y2;
                            include_pt(o, cx, ey);
                        }
                    }
                }
                cx = op->pts[2]; cy = op->pts[3];
                include_pt(o, cx, cy);
                have_cur = true;
                break;
            }
            case XF_PATH_CUBIC: {
                if (have_cur) {
                    include_pt(o, cx, cy);
                    /* Check exact cubic extrema on X and Y: 3*(-p0+3p1-3p2+p3)t^2 + 6*(p0-2p1+p2)t + 3*(p1-p0) = 0 */
                    for (int axis = 0; axis < 2; ++axis) {
                        float p0 = axis ? cy : cx;
                        float p1 = op->pts[axis];
                        float p2 = op->pts[2 + axis];
                        float p3 = op->pts[4 + axis];
                        float a = -p0 + 3.0f * p1 - 3.0f * p2 + p3;
                        float b = 2.0f * (p0 - 2.0f * p1 + p2);
                        float c = p1 - p0;
                        float ts[2] = { -1.0f, -1.0f };
                        if (fabsf(a) < 1e-5f) {
                            if (fabsf(b) > 1e-5f) ts[0] = -c / b;
                        } else {
                            float disc = b * b - 4.0f * a * c;
                            if (disc >= 0.0f) {
                                float sd = sqrtf(disc);
                                ts[0] = (-b - sd) / (2.0f * a);
                                ts[1] = (-b + sd) / (2.0f * a);
                            }
                        }
                        for (int r = 0; r < 2; ++r) {
                            float t = ts[r];
                            if (t > 0.0f && t < 1.0f) {
                                float u = 1.0f - t;
                                float val = u*u*u*p0 + 3.0f*u*u*t*p1 + 3.0f*u*t*t*p2 + t*t*t*p3;
                                if (axis == 0) include_pt(o, val, cy);
                                else include_pt(o, cx, val);
                            }
                        }
                    }
                }
                cx = op->pts[4]; cy = op->pts[5];
                include_pt(o, cx, cy);
                have_cur = true;
                break;
            }
            case XF_PATH_CLOSE:
                break;
        }
    }
}

void xf_sfnt_free_outline(XF_SfntFace *face, XF_SfntOutline *outline) {
    if (!face || !outline) return;
    if (!(outline->capacity & XF_OUTLINE_STACK_BIT)) {
        xf_face_free(face, outline->ops);
    }
    *outline = (XF_SfntOutline){0};
}

/* --- Big-endian writers for WOFF/WOFF2 SFNT reconstruction --- */
static void write16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)(v & 0xFFu);
}
static void write32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)((v >> 16) & 0xFFu);
    p[2] = (uint8_t)((v >> 8) & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

static XF_SfntStatus decode_woff1(XF_SfntFace *f, const uint8_t *hdr44, uint64_t max_sfnt_bytes) {
    uint32_t flavor = read32(hdr44 + 4);
    uint32_t woff_len = read32(hdr44 + 8);
    uint16_t num_tables = read16(hdr44 + 12);
    uint32_t total_sfnt = read32(hdr44 + 16);
    if (!num_tables || woff_len > f->stream.size || total_sfnt < 12u + 16u * (uint32_t)num_tables) {
        return XF_SFNT_ERR_CORRUPT;
    }
    if (max_sfnt_bytes && total_sfnt > max_sfnt_bytes) return XF_SFNT_ERR_LIMIT;

    size_t dir_bytes = (size_t)num_tables * 20u;
    uint8_t *dir = xf_face_alloc(f, dir_bytes);
    if (!dir) return XF_SFNT_ERR_NOMEM;
    XF_SfntStatus st = xf_read_exact(f, 44u, dir, dir_bytes);
    if (st != XF_SFNT_OK) { xf_face_free(f, dir); return st; }

    size_t out_cap = 12u + (size_t)num_tables * 16u;
    for (uint16_t i = 0; i < num_tables; ++i) {
        uint32_t orig_len = read32(dir + i * 20u + 12u);
        size_t padded = ((size_t)orig_len + 3u) & ~(size_t)3u;
        if (padded < orig_len || out_cap > SIZE_MAX - padded) {
            xf_face_free(f, dir);
            return XF_SFNT_ERR_LIMIT;
        }
        out_cap += padded;
    }
    if (max_sfnt_bytes && out_cap > max_sfnt_bytes) {
        xf_face_free(f, dir);
        return XF_SFNT_ERR_LIMIT;
    }

    uint8_t *sfnt_buf = xf_face_alloc(f, out_cap);
    if (!sfnt_buf) { xf_face_free(f, dir); return XF_SFNT_ERR_NOMEM; }
    memset(sfnt_buf, 0, out_cap);

    write32(sfnt_buf, flavor);
    write16(sfnt_buf + 4, num_tables);
    uint16_t sr = 16u, es = 0u;
    while ((uint32_t)sr * 2u <= (uint32_t)num_tables * 16u) { sr = (uint16_t)(sr * 2u); ++es; }
    write16(sfnt_buf + 6, sr);
    write16(sfnt_buf + 8, es);
    write16(sfnt_buf + 10, (uint16_t)(num_tables * 16u - sr));

    size_t cur_off = 12u + (size_t)num_tables * 16u;
    for (uint16_t i = 0; i < num_tables; ++i) {
        const uint8_t *e = dir + i * 20u;
        uint32_t tag      = read32(e);
        uint32_t off      = read32(e + 4);
        uint32_t comp_len = read32(e + 8);
        uint32_t orig_len = read32(e + 12);
        uint32_t csum     = read32(e + 16);
        if (comp_len > orig_len || (uint64_t)off + comp_len > woff_len) {
            st = XF_SFNT_ERR_CORRUPT;
            break;
        }
        if (comp_len == orig_len) {
            st = xf_read_exact(f, off, sfnt_buf + cur_off, orig_len);
            if (st != XF_SFNT_OK) break;
        } else {
            if (!f->decompress.zlib_inflate) { st = XF_SFNT_ERR_UNSUPPORTED; break; }
            uint8_t *cbuf = xf_face_alloc(f, comp_len);
            if (!cbuf) { st = XF_SFNT_ERR_NOMEM; break; }
            st = xf_read_exact(f, off, cbuf, comp_len);
            if (st == XF_SFNT_OK) {
                st = f->decompress.zlib_inflate(f->decompress.user, cbuf, comp_len,
                                                sfnt_buf + cur_off, orig_len);
            }
            xf_face_free(f, cbuf);
            if (st != XF_SFNT_OK) break;
        }
        uint8_t *de = sfnt_buf + 12u + (size_t)i * 16u;
        write32(de, tag);
        write32(de + 4, csum);
        write32(de + 8, (uint32_t)cur_off);
        write32(de + 12, orig_len);
        cur_off += ((size_t)orig_len + 3u) & ~(size_t)3u;
    }

    xf_face_free(f, dir);
    if (st != XF_SFNT_OK) {
        xf_face_free(f, sfnt_buf);
        return st;
    }
    f->owned_sfnt = sfnt_buf;
    f->owned_sfnt_size = out_cap;
    return XF_SFNT_OK;
}

/* --- WOFF2 Decoder --- */
static const uint32_t woff2_known_tags[63] = {
    XF_TAG('c','m','a','p'), XF_TAG('h','e','a','d'), XF_TAG('h','h','e','a'), XF_TAG('h','m','t','x'),
    XF_TAG('m','a','x','p'), XF_TAG('n','a','m','e'), XF_TAG('O','S','/','2'), XF_TAG('p','o','s','t'),
    XF_TAG('c','v','t',' '), XF_TAG('f','p','g','m'), XF_TAG('g','l','y','f'), XF_TAG('l','o','c','a'),
    XF_TAG('p','r','e','p'), XF_TAG('C','F','F',' '), XF_TAG('V','O','R','G'), XF_TAG('E','B','D','T'),
    XF_TAG('E','B','L','C'), XF_TAG('g','a','s','p'), XF_TAG('h','d','m','x'), XF_TAG('k','e','r','n'),
    XF_TAG('L','T','S','H'), XF_TAG('P','C','L','T'), XF_TAG('V','D','M','X'), XF_TAG('v','h','e','a'),
    XF_TAG('v','m','t','x'), XF_TAG('B','A','S','E'), XF_TAG('G','D','E','F'), XF_TAG('G','P','O','S'),
    XF_TAG('G','S','U','B'), XF_TAG('E','B','S','C'), XF_TAG('J','S','T','F'), XF_TAG('M','A','T','H'),
    XF_TAG('C','B','D','T'), XF_TAG('C','B','L','C'), XF_TAG('C','O','L','R'), XF_TAG('C','P','A','L'),
    XF_TAG('S','V','G',' '), XF_TAG('s','b','i','x'), XF_TAG('a','c','n','t'), XF_TAG('a','v','a','r'),
    XF_TAG('b','d','a','t'), XF_TAG('b','l','o','c'), XF_TAG('b','s','l','n'), XF_TAG('c','v','a','r'),
    XF_TAG('f','d','s','c'), XF_TAG('f','e','a','t'), XF_TAG('f','m','t','x'), XF_TAG('f','v','a','r'),
    XF_TAG('g','v','a','r'), XF_TAG('h','s','t','y'), XF_TAG('j','u','s','t'), XF_TAG('l','c','a','r'),
    XF_TAG('m','o','r','t'), XF_TAG('m','o','r','x'), XF_TAG('o','p','b','d'), XF_TAG('p','r','o','p'),
    XF_TAG('t','r','a','k'), XF_TAG('Z','a','p','f'), XF_TAG('S','i','l','f'), XF_TAG('G','l','a','t'),
    XF_TAG('G','l','o','c'), XF_TAG('F','e','a','t'), XF_TAG('S','i','l','l')
};

static bool unpack_base128(const uint8_t **inout_p, const uint8_t *end, uint32_t *out_val) {
    const uint8_t *p = *inout_p;
    if (p >= end || *p == 0x80u) return false;
    uint32_t res = 0;
    for (int i = 0; i < 5; ++i) {
        if (p >= end) return false;
        uint8_t b = *p++;
        if (res & 0xFE000000u) return false;
        res = (res << 7) | (b & 0x7Fu);
        if ((b & 0x80u) == 0u) {
            *out_val = res;
            *inout_p = p;
            return true;
        }
    }
    return false;
}

static bool unpack_255ushort(const uint8_t **inout_p, const uint8_t *end, uint16_t *out_val) {
    const uint8_t *p = *inout_p;
    if (p >= end) return false;
    uint8_t code = *p++;
    uint16_t res = 0;
    if (code == 253u) {
        if ((size_t)(end - p) < 2u) return false;
        res = read16(p);
        p += 2;
    } else if (code == 254u) {
        if (p >= end) return false;
        res = (uint16_t)(506u + *p++);
    } else if (code == 255u) {
        if (p >= end) return false;
        res = (uint16_t)(253u + *p++);
    } else {
        res = code;
    }
    *out_val = res;
    *inout_p = p;
    return true;
}

typedef struct {
    uint8_t *data;
    size_t len;
    size_t cap;
} XF_DynBuf;

static bool dynbuf_append(XF_SfntFace *f, XF_DynBuf *b, const void *src, size_t n) {
    if (!n) return true;
    if (n > SIZE_MAX - b->len) return false;
    if (b->len + n > b->cap) {
        size_t next = b->cap ? b->cap * 2u : 4096u;
        while (next < b->len + n) {
            if (next > SIZE_MAX / 2u) { next = b->len + n; break; }
            next *= 2u;
        }
        uint8_t *grown = xf_face_realloc(f, b->data, b->cap, next);
        if (!grown) return false;
        b->data = grown;
        b->cap = next;
    }
    if (src) memcpy(b->data + b->len, src, n);
    else memset(b->data + b->len, 0, n);
    b->len += n;
    return true;
}

typedef struct {
    uint32_t tag;
    uint32_t orig_len;
    uint32_t xform_len;
    uint32_t raw_off;
    bool transformed;
    uint8_t *reconstructed;
    uint32_t final_len;
} XF_Woff2Entry;

static int32_t woff2_with_sign(uint8_t flag, int32_t baseval) {
    return (flag & 1u) ? baseval : -baseval;
}

static XF_SfntStatus woff2_reconstruct_glyf(XF_SfntFace *f, const uint8_t *src, uint32_t src_len,
                                            uint8_t **out_glyf, uint32_t *out_glyf_len,
                                            uint8_t **out_loca, uint32_t *out_loca_len,
                                            uint16_t *out_index_fmt, uint16_t *out_num_glyphs,
                                            int16_t **out_xmins) {
    if (src_len < 36u) return XF_SFNT_ERR_CORRUPT;
    uint16_t option_flags = read16(src + 2);
    uint16_t num_glyphs   = read16(src + 4);
    uint16_t index_fmt    = read16(src + 6);
    uint32_t n_contour_sz = read32(src + 8);
    uint32_t n_points_sz  = read32(src + 12);
    uint32_t flag_sz      = read32(src + 16);
    uint32_t glyph_sz     = read32(src + 20);
    uint32_t comp_sz      = read32(src + 24);
    uint32_t bbox_sz      = read32(src + 28);
    uint32_t instr_sz     = read32(src + 32);

    if (num_glyphs == 0u || index_fmt > 1u || n_contour_sz != (uint32_t)num_glyphs * 2u) {
        return XF_SFNT_ERR_CORRUPT;
    }
    uint32_t overlap_sz = (option_flags & 1u) ? (((uint32_t)num_glyphs + 7u) >> 3) : 0u;
    uint64_t total_need = 36ULL + n_contour_sz + n_points_sz + flag_sz + glyph_sz +
                          comp_sz + bbox_sz + instr_sz + overlap_sz;
    if (total_need != src_len) return XF_SFNT_ERR_CORRUPT;

    uint32_t bbox_bitmap_sz = (((uint32_t)num_glyphs + 31u) >> 5) << 2;
    if (bbox_bitmap_sz > bbox_sz) return XF_SFNT_ERR_CORRUPT;

    const uint8_t *p_ncontour = src + 36u;
    const uint8_t *p_npoints  = p_ncontour + n_contour_sz;
    const uint8_t *e_npoints  = p_npoints + n_points_sz;
    const uint8_t *p_flags    = e_npoints;
    const uint8_t *e_flags    = p_flags + flag_sz;
    const uint8_t *p_glyph    = e_flags;
    const uint8_t *e_glyph    = p_glyph + glyph_sz;
    const uint8_t *p_comp     = e_glyph;
    const uint8_t *e_comp     = p_comp + comp_sz;
    const uint8_t *bbox_bmap  = e_comp;
    const uint8_t *p_bbox     = bbox_bmap + bbox_bitmap_sz;
    const uint8_t *e_bbox     = bbox_bmap + bbox_sz;
    const uint8_t *p_instr    = e_bbox;
    const uint8_t *e_instr    = p_instr + instr_sz;
    const uint8_t *overlap_bm = overlap_sz ? e_instr : NULL;

    XF_DynBuf glyf_buf = {0};
    uint32_t loca_bytes = (index_fmt == 0u) ? ((uint32_t)(num_glyphs + 1u) * 2u)
                                            : ((uint32_t)(num_glyphs + 1u) * 4u);
    uint8_t *loca_buf = xf_face_alloc(f, loca_bytes);
    int16_t *xmins = xf_face_alloc(f, (size_t)num_glyphs * sizeof(int16_t));
    uint8_t *pt_scratch = NULL;
    size_t pt_cap = 0;
    XF_SfntStatus st = (!loca_buf || !xmins) ? XF_SFNT_ERR_NOMEM : XF_SFNT_OK;
    if (xmins) memset(xmins, 0, (size_t)num_glyphs * sizeof(int16_t));

    for (uint16_t gid = 0; st == XF_SFNT_OK && gid < num_glyphs; ++gid) {
        if (index_fmt == 0u) {
            if (glyf_buf.len >= 0x20000u || (glyf_buf.len & 1u)) { st = XF_SFNT_ERR_CORRUPT; break; }
            write16(loca_buf + (size_t)gid * 2u, (uint16_t)(glyf_buf.len >> 1));
        } else {
            write32(loca_buf + (size_t)gid * 4u, (uint32_t)glyf_buf.len);
        }

        int16_t nc = read_i16(p_ncontour + (size_t)gid * 2u);
        bool has_bbox = (bbox_bmap[gid >> 3] & (0x80u >> (gid & 7u))) != 0u;
        if (nc == 0) {
            if (has_bbox) { st = XF_SFNT_ERR_CORRUPT; break; }
            continue;
        }

        if (nc < 0) {
            /* Composite glyph. */
            if (!has_bbox || (size_t)(e_bbox - p_bbox) < 8u) { st = XF_SFNT_ERR_CORRUPT; break; }
            const uint8_t *comp_start = p_comp;
            bool have_instr = false;
            uint16_t cflags = 0x0020u;
            while (cflags & 0x0020u) {
                if ((size_t)(e_comp - p_comp) < 4u) { st = XF_SFNT_ERR_CORRUPT; break; }
                cflags = read16(p_comp);
                p_comp += 4u;
                size_t extra = (cflags & 0x0001u) ? 4u : 2u;
                if (cflags & 0x0008u) extra += 2u;
                else if (cflags & 0x0040u) extra += 4u;
                else if (cflags & 0x0080u) extra += 8u;
                if ((size_t)(e_comp - p_comp) < extra) { st = XF_SFNT_ERR_CORRUPT; break; }
                p_comp += extra;
                if (cflags & 0x0100u) have_instr = true;
            }
            if (st != XF_SFNT_OK) break;

            uint16_t ilen = 0;
            if (have_instr) {
                if (!unpack_255ushort(&p_glyph, e_glyph, &ilen) ||
                    (size_t)(e_instr - p_instr) < ilen) {
                    st = XF_SFNT_ERR_CORRUPT;
                    break;
                }
            }

            uint8_t ghdr[10];
            write16(ghdr, (uint16_t)nc);
            memcpy(ghdr + 2, p_bbox, 8u);
            xmins[gid] = read_i16(p_bbox);
            p_bbox += 8u;

            if (!dynbuf_append(f, &glyf_buf, ghdr, 10u) ||
                !dynbuf_append(f, &glyf_buf, comp_start, (size_t)(p_comp - comp_start))) {
                st = XF_SFNT_ERR_NOMEM;
                break;
            }
            if (have_instr) {
                uint8_t ib[2];
                write16(ib, ilen);
                if (!dynbuf_append(f, &glyf_buf, ib, 2u) ||
                    !dynbuf_append(f, &glyf_buf, p_instr, ilen)) {
                    st = XF_SFNT_ERR_NOMEM;
                    break;
                }
                p_instr += ilen;
            }
        } else {
            /* Simple glyph (nc > 0). */
            uint16_t num_c = (uint16_t)nc;
            uint8_t end_pts_stack[128];
            uint8_t *end_pts_bytes = end_pts_stack;
            if ((size_t)num_c * 2u > sizeof(end_pts_stack)) {
                end_pts_bytes = xf_face_alloc(f, (size_t)num_c * 2u);
                if (!end_pts_bytes) { st = XF_SFNT_ERR_NOMEM; break; }
            }
            uint32_t total_pts = 0;
            for (uint16_t c = 0; c < num_c; ++c) {
                uint16_t cpts = 0;
                if (!unpack_255ushort(&p_npoints, e_npoints, &cpts) || cpts == 0u) {
                    st = XF_SFNT_ERR_CORRUPT;
                    break;
                }
                total_pts += cpts;
                if (total_pts > 65536u) { st = XF_SFNT_ERR_CORRUPT; break; }
                write16(end_pts_bytes + (size_t)c * 2u, (uint16_t)(total_pts - 1u));
            }
            if (st != XF_SFNT_OK) {
                if (end_pts_bytes != end_pts_stack) xf_face_free(f, end_pts_bytes);
                break;
            }
            if ((size_t)(e_flags - p_flags) < total_pts) {
                if (end_pts_bytes != end_pts_stack) xf_face_free(f, end_pts_bytes);
                st = XF_SFNT_ERR_CORRUPT;
                break;
            }

            /* Scratch per point: int32 dx, int32 dy, uint8 tt_flag, plus x/y output max 5 bytes/pt. */
            size_t need_scratch = (size_t)total_pts * 14u;
            if (need_scratch > pt_cap) {
                uint8_t *ns = xf_face_realloc(f, pt_scratch, pt_cap, need_scratch);
                if (!ns) {
                    if (end_pts_bytes != end_pts_stack) xf_face_free(f, end_pts_bytes);
                    st = XF_SFNT_ERR_NOMEM;
                    break;
                }
                pt_scratch = ns;
                pt_cap = need_scratch;
            }
            uint8_t *tt_flags = pt_scratch;
            uint8_t *x_bytes  = tt_flags + total_pts;
            uint8_t *y_bytes  = x_bytes + (size_t)total_pts * 2u;
            size_t x_blen = 0, y_blen = 0;

            int32_t cur_x = 0, cur_y = 0;
            int32_t calc_xmin = INT32_MAX, calc_ymin = INT32_MAX;
            int32_t calc_xmax = INT32_MIN, calc_ymax = INT32_MIN;

            for (uint32_t pi = 0; pi < total_pts; ++pi) {
                uint8_t raw_fl = *p_flags++;
                bool on_curve = (raw_fl & 0x80u) == 0u;
                uint8_t fl = raw_fl & 0x7Fu;
                size_t nb = (fl < 84u) ? 1u : (fl < 120u) ? 2u : (fl < 124u) ? 3u : 4u;
                if ((size_t)(e_glyph - p_glyph) < nb) { st = XF_SFNT_ERR_CORRUPT; break; }

                int32_t dx = 0, dy = 0;
                if (fl < 10u) {
                    dy = woff2_with_sign(fl, (((int32_t)fl & 14) << 7) + p_glyph[0]);
                } else if (fl < 20u) {
                    dx = woff2_with_sign(fl, ((((int32_t)fl - 10) & 14) << 7) + p_glyph[0]);
                } else if (fl < 84u) {
                    int32_t b0 = (int32_t)fl - 20;
                    int32_t b1 = p_glyph[0];
                    dx = woff2_with_sign(fl, 1 + (b0 & 0x30) + (b1 >> 4));
                    dy = woff2_with_sign((uint8_t)(fl >> 1), 1 + ((b0 & 0x0C) << 2) + (b1 & 0x0F));
                } else if (fl < 120u) {
                    int32_t b0 = (int32_t)fl - 84;
                    dx = woff2_with_sign(fl, 1 + ((b0 / 12) << 8) + p_glyph[0]);
                    dy = woff2_with_sign((uint8_t)(fl >> 1), 1 + (((b0 % 12) >> 2) << 8) + p_glyph[1]);
                } else if (fl < 124u) {
                    int32_t b2 = p_glyph[1];
                    dx = woff2_with_sign(fl, ((int32_t)p_glyph[0] << 4) + (b2 >> 4));
                    dy = woff2_with_sign((uint8_t)(fl >> 1), ((b2 & 0x0F) << 8) + p_glyph[2]);
                } else {
                    dx = woff2_with_sign(fl, ((int32_t)p_glyph[0] << 8) + p_glyph[1]);
                    dy = woff2_with_sign((uint8_t)(fl >> 1), ((int32_t)p_glyph[2] << 8) + p_glyph[3]);
                }
                p_glyph += nb;
                cur_x += dx;
                cur_y += dy;
                if (cur_x < calc_xmin) calc_xmin = cur_x;
                if (cur_x > calc_xmax) calc_xmax = cur_x;
                if (cur_y < calc_ymin) calc_ymin = cur_y;
                if (cur_y > calc_ymax) calc_ymax = cur_y;

                uint8_t tf = on_curve ? 0x01u : 0x00u;
                if (dx == 0) {
                    tf |= 0x10u;
                } else if (dx >= -255 && dx <= 255) {
                    tf |= 0x02u | (dx > 0 ? 0x10u : 0u);
                    x_bytes[x_blen++] = (uint8_t)(dx > 0 ? dx : -dx);
                } else {
                    write16(x_bytes + x_blen, (uint16_t)(int16_t)dx);
                    x_blen += 2u;
                }
                if (dy == 0) {
                    tf |= 0x20u;
                } else if (dy >= -255 && dy <= 255) {
                    tf |= 0x04u | (dy > 0 ? 0x20u : 0u);
                    y_bytes[y_blen++] = (uint8_t)(dy > 0 ? dy : -dy);
                } else {
                    write16(y_bytes + y_blen, (uint16_t)(int16_t)dy);
                    y_blen += 2u;
                }
                tt_flags[pi] = tf;
            }
            if (st != XF_SFNT_OK) {
                if (end_pts_bytes != end_pts_stack) xf_face_free(f, end_pts_bytes);
                break;
            }
            if (overlap_bm && (overlap_bm[gid >> 3] & (0x80u >> (gid & 7u)))) {
                tt_flags[0] |= 0x40u;
            }

            uint16_t ilen = 0;
            if (!unpack_255ushort(&p_glyph, e_glyph, &ilen) ||
                (size_t)(e_instr - p_instr) < ilen) {
                if (end_pts_bytes != end_pts_stack) xf_face_free(f, end_pts_bytes);
                st = XF_SFNT_ERR_CORRUPT;
                break;
            }

            uint8_t ghdr[10];
            write16(ghdr, num_c);
            if (has_bbox) {
                if ((size_t)(e_bbox - p_bbox) < 8u) {
                    if (end_pts_bytes != end_pts_stack) xf_face_free(f, end_pts_bytes);
                    st = XF_SFNT_ERR_CORRUPT;
                    break;
                }
                memcpy(ghdr + 2, p_bbox, 8u);
                xmins[gid] = read_i16(p_bbox);
                p_bbox += 8u;
            } else {
                write16(ghdr + 2, (uint16_t)(int16_t)calc_xmin);
                write16(ghdr + 4, (uint16_t)(int16_t)calc_ymin);
                write16(ghdr + 6, (uint16_t)(int16_t)calc_xmax);
                write16(ghdr + 8, (uint16_t)(int16_t)calc_ymax);
                xmins[gid] = (int16_t)calc_xmin;
            }

            uint8_t ib[2];
            write16(ib, ilen);
            bool ok_app = dynbuf_append(f, &glyf_buf, ghdr, 10u) &&
                          dynbuf_append(f, &glyf_buf, end_pts_bytes, (size_t)num_c * 2u) &&
                          dynbuf_append(f, &glyf_buf, ib, 2u) &&
                          dynbuf_append(f, &glyf_buf, p_instr, ilen) &&
                          dynbuf_append(f, &glyf_buf, tt_flags, total_pts) &&
                          dynbuf_append(f, &glyf_buf, x_bytes, x_blen) &&
                          dynbuf_append(f, &glyf_buf, y_bytes, y_blen);
            if (end_pts_bytes != end_pts_stack) xf_face_free(f, end_pts_bytes);
            if (!ok_app) { st = XF_SFNT_ERR_NOMEM; break; }
            p_instr += ilen;
        }

        if (glyf_buf.len & 1u) {
            if (!dynbuf_append(f, &glyf_buf, NULL, 1u)) { st = XF_SFNT_ERR_NOMEM; break; }
        }
    }

    xf_face_free(f, pt_scratch);
    if (st == XF_SFNT_OK) {
        if (index_fmt == 0u) {
            if (glyf_buf.len >= 0x20000u || (glyf_buf.len & 1u)) st = XF_SFNT_ERR_CORRUPT;
            else write16(loca_buf + (size_t)num_glyphs * 2u, (uint16_t)(glyf_buf.len >> 1));
        } else {
            write32(loca_buf + (size_t)num_glyphs * 4u, (uint32_t)glyf_buf.len);
        }
    }
    if (st != XF_SFNT_OK) {
        xf_face_free(f, glyf_buf.data);
        xf_face_free(f, loca_buf);
        xf_face_free(f, xmins);
        return st;
    }
    *out_glyf = glyf_buf.data;
    *out_glyf_len = (uint32_t)glyf_buf.len;
    *out_loca = loca_buf;
    *out_loca_len = loca_bytes;
    *out_index_fmt = index_fmt;
    *out_num_glyphs = num_glyphs;
    *out_xmins = xmins;
    return XF_SFNT_OK;
}

static XF_SfntStatus woff2_reconstruct_hmtx(XF_SfntFace *f, const uint8_t *src, uint32_t src_len,
                                            uint16_t num_glyphs, uint16_t num_hmetrics,
                                            const int16_t *xmins,
                                            uint8_t **out_hmtx, uint32_t *out_hmtx_len) {
    if (src_len < 1u || num_hmetrics == 0u || num_hmetrics > num_glyphs || !xmins) {
        return XF_SFNT_ERR_CORRUPT;
    }
    uint8_t flags = src[0];
    if ((flags & 0xFCu) != 0u || (flags & 3u) == 0u) return XF_SFNT_ERR_CORRUPT;
    bool has_prop_lsb = (flags & 1u) == 0u;
    bool has_mono_lsb = (flags & 2u) == 0u;
    uint16_t num_mono = (uint16_t)(num_glyphs - num_hmetrics);

    size_t need = 1u + (size_t)num_hmetrics * 2u +
                  (has_prop_lsb ? (size_t)num_hmetrics * 2u : 0u) +
                  (has_mono_lsb ? (size_t)num_mono * 2u : 0u);
    if (need != src_len) return XF_SFNT_ERR_CORRUPT;

    uint32_t out_len = (uint32_t)num_hmetrics * 4u + (uint32_t)num_mono * 2u;
    uint8_t *out = xf_face_alloc(f, out_len);
    if (!out) return XF_SFNT_ERR_NOMEM;

    const uint8_t *p_adv = src + 1u;
    const uint8_t *p_plsb = p_adv + (size_t)num_hmetrics * 2u;
    const uint8_t *p_mlsb = p_plsb + (has_prop_lsb ? (size_t)num_hmetrics * 2u : 0u);

    for (uint16_t i = 0; i < num_hmetrics; ++i) {
        memcpy(out + (size_t)i * 4u, p_adv + (size_t)i * 2u, 2u);
        if (has_prop_lsb) memcpy(out + (size_t)i * 4u + 2u, p_plsb + (size_t)i * 2u, 2u);
        else write16(out + (size_t)i * 4u + 2u, (uint16_t)xmins[i]);
    }
    uint8_t *dst_m = out + (size_t)num_hmetrics * 4u;
    for (uint16_t i = 0; i < num_mono; ++i) {
        if (has_mono_lsb) memcpy(dst_m + (size_t)i * 2u, p_mlsb + (size_t)i * 2u, 2u);
        else write16(dst_m + (size_t)i * 2u, (uint16_t)xmins[num_hmetrics + i]);
    }
    *out_hmtx = out;
    *out_hmtx_len = out_len;
    return XF_SFNT_OK;
}

static XF_SfntStatus decode_woff2(XF_SfntFace *f, const uint8_t *hdr48, uint32_t face_index,
                                  uint64_t max_sfnt_bytes) {
    if (!f->decompress.brotli_decompress) return XF_SFNT_ERR_UNSUPPORTED;

    uint32_t flavor    = read32(hdr48 + 4);
    uint32_t woff2_len = read32(hdr48 + 8);
    uint16_t num_tables = read16(hdr48 + 12);
    uint32_t total_sfnt = read32(hdr48 + 16);
    uint32_t comp_size  = read32(hdr48 + 20);
    if (!num_tables || !comp_size || woff2_len > f->stream.size) return XF_SFNT_ERR_CORRUPT;
    if (max_sfnt_bytes && total_sfnt > max_sfnt_bytes) return XF_SFNT_ERR_LIMIT;

    XF_Woff2Entry *entries = NULL;
    uint8_t *hdr_tail = NULL;
    uint8_t *comp_buf = NULL;
    uint8_t *raw_buf = NULL;
    uint16_t *selected_idx = NULL;
    int16_t *xmins = NULL;
    uint8_t *sfnt_buf = NULL;
    XF_SfntStatus st = XF_SFNT_OK;

    entries = xf_face_alloc(f, (size_t)num_tables * sizeof(XF_Woff2Entry));
    if (!entries) { st = XF_SFNT_ERR_NOMEM; goto cleanup; }
    memset(entries, 0, (size_t)num_tables * sizeof(XF_Woff2Entry));

    /* Read variable-length directory + collection header (bounded before compressed block). */
    size_t max_dir_bytes = woff2_len - 48u - comp_size;
    if (max_dir_bytes == 0u || max_dir_bytes > 1024u * 1024u) { st = XF_SFNT_ERR_CORRUPT; goto cleanup; }
    hdr_tail = xf_face_alloc(f, max_dir_bytes);
    if (!hdr_tail) { st = XF_SFNT_ERR_NOMEM; goto cleanup; }
    st = xf_read_exact(f, 48u, hdr_tail, max_dir_bytes);
    if (st != XF_SFNT_OK) goto cleanup;

    const uint8_t *p = hdr_tail;
    const uint8_t *end = hdr_tail + max_dir_bytes;
    uint64_t raw_total = 0;
    for (uint16_t i = 0; i < num_tables; ++i) {
        if (p >= end) { st = XF_SFNT_ERR_CORRUPT; goto cleanup; }
        uint8_t fl = *p++;
        uint8_t tag_idx = fl & 0x3Fu;
        uint8_t xver = fl >> 6;
        uint32_t tag = 0;
        if (tag_idx == 63u) {
            if ((size_t)(end - p) < 4u) { st = XF_SFNT_ERR_CORRUPT; goto cleanup; }
            tag = read32(p);
            p += 4u;
        } else {
            tag = woff2_known_tags[tag_idx];
        }
        uint32_t orig_len = 0;
        if (!unpack_base128(&p, end, &orig_len)) { st = XF_SFNT_ERR_CORRUPT; goto cleanup; }
        bool is_glyf_loca = (tag == XF_TAG('g','l','y','f') || tag == XF_TAG('l','o','c','a'));
        bool xformed = is_glyf_loca ? (xver != 3u) : (xver != 0u);
        uint32_t xlen = orig_len;
        if (xformed) {
            if ((is_glyf_loca && xver != 0u) || (!is_glyf_loca && (tag != XF_TAG('h','m','t','x') || xver != 1u))) {
                st = XF_SFNT_ERR_UNSUPPORTED;
                goto cleanup;
            }
            if (!unpack_base128(&p, end, &xlen)) { st = XF_SFNT_ERR_CORRUPT; goto cleanup; }
            if (tag == XF_TAG('l','o','c','a') && xlen != 0u) { st = XF_SFNT_ERR_CORRUPT; goto cleanup; }
        }
        entries[i] = (XF_Woff2Entry){
            .tag = tag, .orig_len = orig_len, .xform_len = xlen,
            .raw_off = (uint32_t)raw_total, .transformed = xformed, .final_len = orig_len
        };
        raw_total += xlen;
        if (raw_total > UINT32_MAX || (max_sfnt_bytes && raw_total > max_sfnt_bytes * 2u)) {
            st = XF_SFNT_ERR_LIMIT;
            goto cleanup;
        }
    }

    uint16_t sel_count = num_tables;
    uint32_t out_flavor = flavor;
    selected_idx = xf_face_alloc(f, (size_t)num_tables * sizeof(uint16_t));
    if (!selected_idx) { st = XF_SFNT_ERR_NOMEM; goto cleanup; }

    if (flavor == XF_TAG('t','t','c','f')) {
        if ((size_t)(end - p) < 4u) { st = XF_SFNT_ERR_CORRUPT; goto cleanup; }
        p += 4u; /* version */
        uint16_t num_fonts = 0;
        if (!unpack_255ushort(&p, end, &num_fonts) || face_index >= num_fonts) {
            st = XF_SFNT_ERR_INVALID;
            goto cleanup;
        }
        for (uint16_t fi = 0; fi < num_fonts; ++fi) {
            uint16_t ftables = 0;
            if (!unpack_255ushort(&p, end, &ftables) || !ftables || ftables > num_tables ||
                (size_t)(end - p) < 4u) {
                st = XF_SFNT_ERR_CORRUPT;
                goto cleanup;
            }
            uint32_t fflav = read32(p);
            p += 4u;
            for (uint16_t ti = 0; ti < ftables; ++ti) {
                uint16_t idx = 0;
                if (!unpack_255ushort(&p, end, &idx) || idx >= num_tables) {
                    st = XF_SFNT_ERR_CORRUPT;
                    goto cleanup;
                }
                if (fi == face_index) selected_idx[ti] = idx;
            }
            if (fi == face_index) {
                sel_count = ftables;
                out_flavor = fflav;
            }
        }
    } else {
        if (face_index != 0u) { st = XF_SFNT_ERR_INVALID; goto cleanup; }
        for (uint16_t i = 0; i < num_tables; ++i) selected_idx[i] = i;
    }

    uint64_t comp_offset = 48u + (uint64_t)(p - hdr_tail);
    if (comp_offset + comp_size > woff2_len) { st = XF_SFNT_ERR_CORRUPT; goto cleanup; }

    comp_buf = xf_face_alloc(f, comp_size);
    raw_buf = xf_face_alloc(f, (size_t)raw_total ? (size_t)raw_total : 1u);
    if (!comp_buf || !raw_buf) { st = XF_SFNT_ERR_NOMEM; goto cleanup; }
    st = xf_read_exact(f, comp_offset, comp_buf, comp_size);
    if (st != XF_SFNT_OK) goto cleanup;

    size_t dec_size = (size_t)raw_total;
    st = f->decompress.brotli_decompress(f->decompress.user, comp_buf, comp_size, raw_buf, &dec_size);
    if (st != XF_SFNT_OK) goto cleanup;
    if (dec_size != (size_t)raw_total) { st = XF_SFNT_ERR_CORRUPT; goto cleanup; }
    xf_face_free(f, comp_buf);
    comp_buf = NULL;

    /* Reconstruct transformed glyf/loca/hmtx for the selected face. */
    int glyf_i = -1, loca_i = -1, head_i = -1, hhea_i = -1, maxp_i = -1, hmtx_i = -1;
    for (uint16_t si = 0; si < sel_count; ++si) {
        uint16_t ti = selected_idx[si];
        uint32_t tag = entries[ti].tag;
        if (tag == XF_TAG('g','l','y','f')) glyf_i = (int)ti;
        else if (tag == XF_TAG('l','o','c','a')) loca_i = (int)ti;
        else if (tag == XF_TAG('h','e','a','d')) head_i = (int)ti;
        else if (tag == XF_TAG('h','h','e','a')) hhea_i = (int)ti;
        else if (tag == XF_TAG('m','a','x','p')) maxp_i = (int)ti;
        else if (tag == XF_TAG('h','m','t','x')) hmtx_i = (int)ti;
    }

    uint16_t rec_index_fmt = 0, rec_num_glyphs = 0;
    bool have_rec_glyf = false;
    if (glyf_i >= 0 && entries[glyf_i].transformed) {
        if (loca_i < 0 || !entries[loca_i].transformed) { st = XF_SFNT_ERR_CORRUPT; goto cleanup; }
        uint8_t *g_out = NULL, *l_out = NULL;
        uint32_t g_len = 0, l_len = 0;
        st = woff2_reconstruct_glyf(f, raw_buf + entries[glyf_i].raw_off, entries[glyf_i].xform_len,
                                    &g_out, &g_len, &l_out, &l_len,
                                    &rec_index_fmt, &rec_num_glyphs, &xmins);
        if (st != XF_SFNT_OK) goto cleanup;
        entries[glyf_i].reconstructed = g_out;
        entries[glyf_i].final_len = g_len;
        entries[loca_i].reconstructed = l_out;
        entries[loca_i].final_len = l_len;
        have_rec_glyf = true;
    }

    if (hmtx_i >= 0 && entries[hmtx_i].transformed) {
        if (hhea_i < 0 || entries[hhea_i].xform_len < 36u || maxp_i < 0 || entries[maxp_i].xform_len < 6u) {
            st = XF_SFNT_ERR_CORRUPT;
            goto cleanup;
        }
        uint16_t nhm = read16(raw_buf + entries[hhea_i].raw_off + 34u);
        uint16_t ng  = read16(raw_buf + entries[maxp_i].raw_off + 4u);
        if (!xmins) {
            /* Untransformed glyf with transformed hmtx: extract xMin from untransformed loca+glyf. */
            if (glyf_i < 0 || loca_i < 0 || head_i < 0 || entries[head_i].xform_len < 54u || ng == 0u) {
                st = XF_SFNT_ERR_CORRUPT;
                goto cleanup;
            }
            uint16_t ifmt = read16(raw_buf + entries[head_i].raw_off + 50u);
            const uint8_t *l_ptr = raw_buf + entries[loca_i].raw_off;
            uint32_t l_sz = entries[loca_i].xform_len;
            const uint8_t *g_ptr = raw_buf + entries[glyf_i].raw_off;
            uint32_t g_sz = entries[glyf_i].xform_len;
            xmins = xf_face_alloc(f, (size_t)ng * sizeof(int16_t));
            if (!xmins) { st = XF_SFNT_ERR_NOMEM; goto cleanup; }
            memset(xmins, 0, (size_t)ng * sizeof(int16_t));
            for (uint16_t g = 0; g < ng; ++g) {
                uint32_t o0 = 0, o1 = 0;
                if (ifmt == 0u && (size_t)(g + 1u) * 2u + 2u <= l_sz) {
                    o0 = (uint32_t)read16(l_ptr + g * 2u) * 2u;
                    o1 = (uint32_t)read16(l_ptr + (g + 1u) * 2u) * 2u;
                } else if (ifmt == 1u && (size_t)(g + 1u) * 4u + 4u <= l_sz) {
                    o0 = read32(l_ptr + g * 4u);
                    o1 = read32(l_ptr + (g + 1u) * 4u);
                }
                if (o1 > o0 && o0 + 10u <= g_sz && read_i16(g_ptr + o0) != 0) {
                    xmins[g] = read_i16(g_ptr + o0 + 2u);
                }
            }
        } else if (rec_num_glyphs != ng) {
            st = XF_SFNT_ERR_CORRUPT;
            goto cleanup;
        }
        uint8_t *h_out = NULL;
        uint32_t h_len = 0;
        st = woff2_reconstruct_hmtx(f, raw_buf + entries[hmtx_i].raw_off, entries[hmtx_i].xform_len,
                                    ng, nhm, xmins, &h_out, &h_len);
        if (st != XF_SFNT_OK) goto cleanup;
        entries[hmtx_i].reconstructed = h_out;
        entries[hmtx_i].final_len = h_len;
    }

    size_t sfnt_size = 12u + (size_t)sel_count * 16u;
    for (uint16_t si = 0; si < sel_count; ++si) {
        uint32_t tlen = entries[selected_idx[si]].final_len;
        size_t pad = ((size_t)tlen + 3u) & ~(size_t)3u;
        if (pad < tlen || sfnt_size > SIZE_MAX - pad) { st = XF_SFNT_ERR_LIMIT; goto cleanup; }
        sfnt_size += pad;
    }
    if (max_sfnt_bytes && sfnt_size > max_sfnt_bytes) { st = XF_SFNT_ERR_LIMIT; goto cleanup; }

    sfnt_buf = xf_face_alloc(f, sfnt_size);
    if (!sfnt_buf) { st = XF_SFNT_ERR_NOMEM; goto cleanup; }
    memset(sfnt_buf, 0, sfnt_size);

    write32(sfnt_buf, out_flavor);
    write16(sfnt_buf + 4, sel_count);
    uint16_t sr = 16u, es = 0u;
    while ((uint32_t)sr * 2u <= (uint32_t)sel_count * 16u) { sr = (uint16_t)(sr * 2u); ++es; }
    write16(sfnt_buf + 6, sr);
    write16(sfnt_buf + 8, es);
    write16(sfnt_buf + 10, (uint16_t)(sel_count * 16u - sr));

    size_t cur_off = 12u + (size_t)sel_count * 16u;
    for (uint16_t si = 0; si < sel_count; ++si) {
        const XF_Woff2Entry *e = &entries[selected_idx[si]];
        const uint8_t *src_bytes = e->reconstructed ? e->reconstructed : (raw_buf + e->raw_off);
        uint32_t len = e->final_len;
        if (!e->reconstructed && e->transformed) { st = XF_SFNT_ERR_UNSUPPORTED; goto cleanup; }
        if (len) memcpy(sfnt_buf + cur_off, src_bytes, len);
        if (e->tag == XF_TAG('h','e','a','d') && have_rec_glyf && len >= 52u) {
            write16(sfnt_buf + cur_off + 50u, rec_index_fmt);
        }
        uint8_t *de = sfnt_buf + 12u + (size_t)si * 16u;
        write32(de, e->tag);
        write32(de + 4, 0u);
        write32(de + 8, (uint32_t)cur_off);
        write32(de + 12, len);
        cur_off += ((size_t)len + 3u) & ~(size_t)3u;
    }

    f->owned_sfnt = sfnt_buf;
    f->owned_sfnt_size = sfnt_size;
    sfnt_buf = NULL;

cleanup:
    if (entries) {
        for (uint16_t i = 0; i < num_tables; ++i) xf_face_free(f, entries[i].reconstructed);
        xf_face_free(f, entries);
    }
    xf_face_free(f, sfnt_buf);
    xf_face_free(f, xmins);
    xf_face_free(f, selected_idx);
    xf_face_free(f, raw_buf);
    xf_face_free(f, comp_buf);
    xf_face_free(f, hdr_tail);
    return st;
}

static XF_SfntStatus parse_sfnt_headers(XF_SfntFace *f, uint32_t dir_offset) {
    uint64_t total_size = f->owned_sfnt ? f->owned_sfnt_size : f->stream.size;
    if ((uint64_t)dir_offset + 12u > total_size) return XF_SFNT_ERR_CORRUPT;

    uint8_t dhdr[12];
    XF_SfntStatus st = xf_read_exact(f, dir_offset, dhdr, 12u);
    if (st != XF_SFNT_OK) return st;
    uint32_t sfnt_ver = read32(dhdr);
    if (sfnt_ver != 0x00010000u && sfnt_ver != XF_TAG('O','T','T','O') &&
        sfnt_ver != XF_TAG('t','r','u','e') && sfnt_ver != XF_TAG('t','y','p','1')) {
        return XF_SFNT_ERR_UNSUPPORTED;
    }
    uint16_t num_tables = read16(dhdr + 4);
    if (!num_tables || num_tables > 512u ||
        (uint64_t)dir_offset + 12u + (uint64_t)num_tables * 16u > total_size) {
        return XF_SFNT_ERR_CORRUPT;
    }

    size_t raw_dir_sz = (size_t)num_tables * 16u;
    uint8_t *raw_dir = xf_face_alloc(f, raw_dir_sz);
    f->tables = xf_face_alloc(f, (size_t)num_tables * sizeof(XF_SfntTableEntry));
    if (!raw_dir || !f->tables) {
        xf_face_free(f, raw_dir);
        return XF_SFNT_ERR_NOMEM;
    }
    f->num_tables = num_tables;
    st = xf_read_exact(f, (uint64_t)dir_offset + 12u, raw_dir, raw_dir_sz);
    if (st != XF_SFNT_OK) { xf_face_free(f, raw_dir); return st; }

    for (uint16_t i = 0; i < num_tables; ++i) {
        const uint8_t *e = raw_dir + (size_t)i * 16u;
        uint32_t tag = read32(e);
        uint32_t off = read32(e + 8);
        uint32_t len = read32(e + 12);
        if ((uint64_t)off + len > total_size) {
            xf_face_free(f, raw_dir);
            return XF_SFNT_ERR_CORRUPT;
        }
        f->tables[i] = (XF_SfntTableEntry){ .tag = tag, .offset = off, .length = len };
    }
    xf_face_free(f, raw_dir);

    /* Mandatory 'head' and 'maxp'. */
    const XF_SfntTableEntry *head_e = xf_find_table(f, XF_TAG('h','e','a','d'));
    const XF_SfntTableEntry *maxp_e = xf_find_table(f, XF_TAG('m','a','x','p'));
    if (!head_e || head_e->length < 54u || !maxp_e || maxp_e->length < 6u) {
        return XF_SFNT_ERR_CORRUPT;
    }

    uint8_t head_b[54], maxp_b[6];
    st = xf_read_exact(f, head_e->offset, head_b, 54u);
    if (st != XF_SFNT_OK) return st;
    st = xf_read_exact(f, maxp_e->offset, maxp_b, 6u);
    if (st != XF_SFNT_OK) return st;

    if (read32(head_b + 12) != 0x5F0F3CF5u) return XF_SFNT_ERR_CORRUPT;
    uint16_t upem = read16(head_b + 18);
    if (upem < 16u || upem > 16384u) return XF_SFNT_ERR_CORRUPT;
    uint16_t num_glyphs = read16(maxp_b + 4);
    if (!num_glyphs) return XF_SFNT_ERR_CORRUPT;

    f->info.units_per_em = upem;
    f->info.num_glyphs = num_glyphs;
    f->info.bbox_xmin = read_i16(head_b + 36);
    f->info.bbox_ymin = read_i16(head_b + 38);
    f->info.bbox_xmax = read_i16(head_b + 40);
    f->info.bbox_ymax = read_i16(head_b + 42);
    uint16_t mac_style = read16(head_b + 44);
    if (mac_style & 1u) f->info.style_flags |= XF_STYLE_BOLD;
    if (mac_style & 2u) f->info.style_flags |= XF_STYLE_ITALIC;
    f->index_to_loc_format = read16(head_b + 50);

    /* Optional 'OS/2'. */
    uint16_t fs_selection = 0;
    const XF_SfntTableEntry *os2_e = xf_find_table(f, XF_TAG('O','S','/','2'));
    if (os2_e && os2_e->length >= 78u) {
        uint8_t os2_b[96];
        size_t want = os2_e->length < sizeof(os2_b) ? os2_e->length : sizeof(os2_b);
        st = xf_read_exact(f, os2_e->offset, os2_b, want);
        if (st != XF_SFNT_OK) return st;
        uint16_t ver = read16(os2_b);
        if (ver != 0xFFFFu) {
            f->info.has_os2 = true;
            f->info.os2_version = ver;
            f->info.os2_x_avg_char_width = read_i16(os2_b + 2);
            f->info.os2_us_weight_class = read16(os2_b + 4);
            fs_selection = read16(os2_b + 62);
            if (fs_selection & 0x0020u) f->info.style_flags |= XF_STYLE_BOLD;
            if (fs_selection & 0x0001u) f->info.style_flags |= XF_STYLE_ITALIC;
            f->info.os2_typo_ascender  = read_i16(os2_b + 68);
            f->info.os2_typo_descender = read_i16(os2_b + 70);
            f->info.os2_typo_line_gap  = read_i16(os2_b + 72);
            f->info.os2_win_ascent     = read16(os2_b + 74);
            f->info.os2_win_descent    = read16(os2_b + 76);
            if (ver >= 2u && want >= 90u) {
                f->info.os2_sx_height    = read_i16(os2_b + 86);
                f->info.os2_s_cap_height = read_i16(os2_b + 88);
            }
        }
    }

    /* 'hhea' metrics (matching FreeType sfobjs.c priority). */
    const XF_SfntTableEntry *hhea_e = xf_find_table(f, XF_TAG('h','h','e','a'));
    int16_t hhea_asc = 0, hhea_desc = 0, hhea_gap = 0;
    if (hhea_e && hhea_e->length >= 36u) {
        uint8_t hb[36];
        st = xf_read_exact(f, hhea_e->offset, hb, 36u);
        if (st != XF_SFNT_OK) return st;
        hhea_asc  = read_i16(hb + 4);
        hhea_desc = read_i16(hb + 6);
        hhea_gap  = read_i16(hb + 8);
        f->info.max_advance_width = read16(hb + 10);
        f->number_of_hmetrics = read16(hb + 34);
    }

    if (f->info.has_os2 && (fs_selection & 0x0080u) &&
        (f->info.os2_typo_ascender != 0 || f->info.os2_typo_descender != 0)) {
        f->info.ascender  = f->info.os2_typo_ascender;
        f->info.descender = f->info.os2_typo_descender;
        int32_t h32 = (int32_t)f->info.ascender - (int32_t)f->info.descender + f->info.os2_typo_line_gap;
        f->info.height = (int16_t)(h32 > INT16_MAX ? INT16_MAX : (h32 < 0 ? 0 : h32));
    } else if (hhea_asc != 0 || hhea_desc != 0) {
        f->info.ascender  = hhea_asc;
        f->info.descender = hhea_desc;
        int32_t h32 = (int32_t)hhea_asc - (int32_t)hhea_desc + hhea_gap;
        f->info.height = (int16_t)(h32 > INT16_MAX ? INT16_MAX : (h32 < 0 ? 0 : h32));
    } else if (f->info.has_os2) {
        if (f->info.os2_typo_ascender != 0 || f->info.os2_typo_descender != 0) {
            f->info.ascender  = f->info.os2_typo_ascender;
            f->info.descender = f->info.os2_typo_descender;
            f->info.height    = (int16_t)(f->info.ascender - f->info.descender + f->info.os2_typo_line_gap);
        } else {
            f->info.ascender  = (int16_t)f->info.os2_win_ascent;
            f->info.descender = -(int16_t)f->info.os2_win_descent;
            f->info.height    = (int16_t)(f->info.ascender - f->info.descender);
        }
    }

    const XF_SfntTableEntry *kern_e = xf_find_table(f, XF_TAG('k','e','r','n'));
    f->info.has_kerning = (kern_e && kern_e->length >= 18u);

    const XF_SfntTableEntry *colr_e = xf_find_table(f, XF_TAG('C','O','L','R'));
    const XF_SfntTableEntry *cpal_e = xf_find_table(f, XF_TAG('C','P','A','L'));
    const XF_SfntTableEntry *cbdt_e = xf_find_table(f, XF_TAG('C','B','D','T'));
    const XF_SfntTableEntry *cblc_e = xf_find_table(f, XF_TAG('C','B','L','C'));
    f->info.has_color = (colr_e && cpal_e) || (cbdt_e && cblc_e);

    /* Optional 'fvar' variation axes. */
    const XF_SfntTableEntry *fvar_e = xf_find_table(f, XF_TAG('f','v','a','r'));
    if (fvar_e && fvar_e->length >= 16u) {
        uint8_t fh[16];
        st = xf_read_exact(f, fvar_e->offset, fh, 16u);
        if (st != XF_SFNT_OK) return st;
        uint16_t axes_off  = read16(fh + 4);
        uint16_t axis_cnt  = read16(fh + 8);
        uint16_t axis_size = read16(fh + 10);
        if (read16(fh) == 1u && axis_cnt > 0u && axis_cnt <= 64u && axis_size >= 20u &&
            (uint64_t)axes_off + (uint64_t)axis_cnt * axis_size <= fvar_e->length) {
            f->axes = xf_face_alloc(f, (size_t)axis_cnt * sizeof(XF_VarAxis));
            f->norm_coords = xf_face_alloc(f, (size_t)axis_cnt * sizeof(int16_t));
            if (!f->axes || !f->norm_coords) return XF_SFNT_ERR_NOMEM;
            memset(f->norm_coords, 0, (size_t)axis_cnt * sizeof(int16_t));
            f->axis_count = axis_cnt;
            f->info.axis_count = axis_cnt;
            for (uint16_t a = 0; a < axis_cnt; ++a) {
                uint8_t ar[20];
                st = xf_read_exact(f, (uint64_t)fvar_e->offset + axes_off + (uint64_t)a * axis_size, ar, 20u);
                if (st != XF_SFNT_OK) return st;
                f->axes[a] = (XF_VarAxis){
                    .tag     = read32(ar),
                    .min_val = (float)read_i32(ar + 4) / 65536.0f,
                    .def_val = (float)read_i32(ar + 8) / 65536.0f,
                    .max_val = (float)read_i32(ar + 12) / 65536.0f
                };
            }
        }
    }

    /* Outline source: 'CFF ' or 'glyf'+'loca' or color-bitmap-only. */
    const XF_SfntTableEntry *cff_e  = xf_find_table(f, XF_TAG('C','F','F',' '));
    const XF_SfntTableEntry *glyf_e = xf_find_table(f, XF_TAG('g','l','y','f'));
    const XF_SfntTableEntry *loca_e = xf_find_table(f, XF_TAG('l','o','c','a'));
    if (cff_e && cff_e->length >= 4u) {
        st = xf_cff_init(f, cff_e->offset, cff_e->length, false);
        if (st != XF_SFNT_OK) return st;
    } else if (!((glyf_e && loca_e) || (cbdt_e && cblc_e))) {
        return XF_SFNT_ERR_UNSUPPORTED;
    }
    return XF_SFNT_OK;
}

XF_SfntStatus xf_sfnt_open(const XF_SfntStream *stream, uint32_t face_index,
                           uint64_t max_sfnt_bytes, const XF_SfntAlloc *alloc,
                           const XF_SfntDecompress *decompress, XF_SfntFace **out) {
    if (out) *out = NULL;
    if (!stream || !out || stream->size < 4u || (!stream->memory && !stream->read_at)) {
        return XF_SFNT_ERR_INVALID;
    }

    XF_SfntFace *f = xf_alloc(alloc, sizeof(XF_SfntFace));
    if (!f) return XF_SFNT_ERR_NOMEM;
    memset(f, 0, sizeof(*f));
    if (alloc) f->alloc = *alloc;
    f->stream = *stream;
    if (decompress) f->decompress = *decompress;

    uint8_t hdr[48] = {0};
    size_t avail = stream->size < sizeof(hdr) ? (size_t)stream->size : sizeof(hdr);
    XF_SfntStatus st = xf_read_exact(f, 0u, hdr, avail);
    if (st != XF_SFNT_OK) { xf_sfnt_close(f); return st; }

    /* Standalone raw CFF check (\x01\x00<hdrSize>=4><offSize 1..4>). */
    if (hdr[0] == 1u && hdr[1] == 0u && hdr[2] >= 4u && hdr[3] >= 1u && hdr[3] <= 4u) {
        if (face_index != 0u) { xf_sfnt_close(f); return XF_SFNT_ERR_INVALID; }
        if ((max_sfnt_bytes && stream->size > max_sfnt_bytes) || stream->size > UINT32_MAX) {
            xf_sfnt_close(f);
            return XF_SFNT_ERR_LIMIT;
        }
        st = xf_cff_init(f, 0u, (uint32_t)stream->size, true);
        if (st != XF_SFNT_OK) { xf_sfnt_close(f); return st; }
        *out = f;
        return XF_SFNT_OK;
    }

    XF_SourceInfo src_info = {0};
    XF_SourceStatus sst = xf_font_header(hdr, avail, stream->size, max_sfnt_bytes, &src_info);
    if (sst != XF_SOURCE_OK) {
        xf_sfnt_close(f);
        if (sst == XF_SOURCE_LIMIT) return XF_SFNT_ERR_LIMIT;
        if (sst == XF_SOURCE_UNSUPPORTED) return XF_SFNT_ERR_UNSUPPORTED;
        return XF_SFNT_ERR_CORRUPT;
    }

    uint32_t dir_offset = 0u;
    if (src_info.container == XF_WOFF) {
        if (face_index != 0u) { xf_sfnt_close(f); return XF_SFNT_ERR_INVALID; }
        st = decode_woff1(f, hdr, max_sfnt_bytes);
    } else if (src_info.container == XF_WOFF2) {
        st = decode_woff2(f, hdr, face_index, max_sfnt_bytes);
    } else if (src_info.container == XF_COLLECTION) {
        if (face_index >= src_info.face_count) { xf_sfnt_close(f); return XF_SFNT_ERR_INVALID; }
        uint8_t ob[4];
        st = xf_read_exact(f, 12u + (uint64_t)face_index * 4u, ob, 4u);
        if (st == XF_SFNT_OK) dir_offset = read32(ob);
    } else {
        if (face_index != 0u) { xf_sfnt_close(f); return XF_SFNT_ERR_INVALID; }
    }

    if (st == XF_SFNT_OK) st = parse_sfnt_headers(f, dir_offset);
    if (st != XF_SFNT_OK) {
        xf_sfnt_close(f);
        return st;
    }
    *out = f;
    return XF_SFNT_OK;
}

void xf_sfnt_close(XF_SfntFace *f) {
    if (!f) return;
    XF_SfntAlloc alloc = f->alloc;
#ifndef XFONT_LITE
    xf_ot_cache_free(f);
    if (f->owned_tables & XF_TBL_OWN_GDEF) xf_face_free(f, (void *)f->gdef_data);
    if (f->owned_tables & XF_TBL_OWN_GSUB) xf_face_free(f, (void *)f->gsub_data);
    if (f->owned_tables & XF_TBL_OWN_GPOS) xf_face_free(f, (void *)f->gpos_data);
#endif
    if (f->owned_tables & XF_TBL_OWN_CMAP) xf_face_free(f, (void *)f->cmap_data);
    if (f->owned_tables & XF_TBL_OWN_HMTX) xf_face_free(f, (void *)f->hmtx_data);
    if (f->owned_tables & XF_TBL_OWN_HVAR) xf_face_free(f, (void *)f->hvar_data);
    if (f->owned_tables & XF_TBL_OWN_KERN) xf_face_free(f, (void *)f->kern_data);
    if (f->owned_tables & XF_TBL_OWN_BASE) xf_face_free(f, (void *)f->base_data);
    if (f->owned_tables & XF_TBL_OWN_COLR) xf_face_free(f, (void *)f->colr_data);
    if (f->owned_tables & XF_TBL_OWN_CPAL) xf_face_free(f, (void *)f->cpal_data);
    if (f->owned_tables & XF_TBL_OWN_CBLC) xf_face_free(f, (void *)f->cblc_data);
    xf_face_free(f, f->owned_sfnt);
    xf_face_free(f, f->tables);
    xf_face_free(f, f->cff_fd_array);
    xf_face_free(f, f->axes);
    xf_face_free(f, f->norm_coords);
    xf_free(&alloc, f);
}

void xf_sfnt_info(const XF_SfntFace *face, XF_SfntFaceInfo *out) {
    if (!out) return;
    *out = face ? face->info : (XF_SfntFaceInfo){0};
}

void xf_sfnt_set_filter(XF_SfntFace *face, XF_CodepointFilter filter, void *user) {
    if (!face) return;
    face->filter = filter;
    face->filter_user = user;
}

/* --- Variation Axes & ItemVariationStore --- */
XF_SfntStatus xf_sfnt_set_variations(XF_SfntFace *f, const XF_SfntVariation *coords, size_t count) {
    if (!f) return XF_SFNT_ERR_INVALID;
    if (!f->axis_count) return XF_SFNT_OK;

    const uint8_t *avar = NULL;
    uint32_t avar_len = 0;
    bool avar_owned = false;
    XF_SfntStatus st = xf_load_table_view(f, XF_TAG('a','v','a','r'), &avar, &avar_len, &avar_owned);
    if (st != XF_SFNT_OK && st != XF_SFNT_ERR_NOT_FOUND) return st;

    bool any_nonzero = false;
    size_t avar_pos = 8u;
    bool avar_ok = (avar && avar_len >= 8u && read16(avar) == 1u && read16(avar + 6) == f->axis_count);

    for (uint16_t a = 0; a < f->axis_count; ++a) {
        const XF_VarAxis *ax = &f->axes[a];
        float v = ax->def_val;
        for (size_t i = 0; i < count; ++i) {
            if (coords[i].tag == ax->tag) v = coords[i].value;
        }
        if (v < ax->min_val) v = ax->min_val;
        if (v > ax->max_val) v = ax->max_val;
        float norm = 0.0f;
        if (v < ax->def_val && ax->def_val > ax->min_val) {
            norm = (v - ax->def_val) / (ax->def_val - ax->min_val);
        } else if (v > ax->def_val && ax->max_val > ax->def_val) {
            norm = (v - ax->def_val) / (ax->max_val - ax->def_val);
        }

        if (avar_ok && avar_pos + 2u <= avar_len) {
            uint16_t map_cnt = read16(avar + avar_pos);
            avar_pos += 2u;
            if (avar_pos + (size_t)map_cnt * 4u <= avar_len && map_cnt >= 2u) {
                float mapped = norm;
                for (uint16_t m = 0; m + 1u < map_cnt; ++m) {
                    float f0 = (float)read_i16(avar + avar_pos + m * 4u) / 16384.0f;
                    float t0 = (float)read_i16(avar + avar_pos + m * 4u + 2u) / 16384.0f;
                    float f1 = (float)read_i16(avar + avar_pos + (m + 1u) * 4u) / 16384.0f;
                    float t1 = (float)read_i16(avar + avar_pos + (m + 1u) * 4u + 2u) / 16384.0f;
                    if (norm <= f0 && m == 0u) { mapped = t0; break; }
                    if (norm >= f0 && norm <= f1) {
                        mapped = (f1 > f0) ? (t0 + (t1 - t0) * ((norm - f0) / (f1 - f0))) : t0;
                        break;
                    }
                    if (m + 2u == map_cnt && norm >= f1) mapped = t1;
                }
                norm = mapped;
                avar_pos += (size_t)map_cnt * 4u;
            } else {
                avar_ok = false;
            }
        }

        if (norm < -1.0f) norm = -1.0f;
        if (norm > 1.0f) norm = 1.0f;
        int32_t q = (int32_t)lroundf(norm * 16384.0f);
        if (q < -16384) q = -16384;
        if (q > 16384) q = 16384;
        f->norm_coords[a] = (int16_t)q;
        if (q != 0) any_nonzero = true;
    }

    if (avar_owned) xf_face_free(f, (void *)avar);
    f->has_active_vars = any_nonzero;
    return XF_SFNT_OK;
}

XF_SfntStatus xf_varstore_delta(const uint8_t *store, uint32_t store_len,
                                uint16_t outer_idx, uint16_t inner_idx,
                                const int16_t *coords, uint16_t coord_count,
                                int32_t *out_delta) {
    *out_delta = 0;
    if (!store || store_len < 8u || !coords || !coord_count) return XF_SFNT_OK;
    if (read16(store) != 1u) return XF_SFNT_OK;
    uint32_t reg_off  = read32(store + 2);
    uint16_t data_cnt = read16(store + 6);
    if (outer_idx >= data_cnt || 8u + (uint64_t)data_cnt * 4u > store_len || reg_off + 4u > store_len) {
        return XF_SFNT_OK;
    }

    uint16_t axis_cnt = read16(store + reg_off);
    uint16_t reg_cnt  = read16(store + reg_off + 2u);
    if ((uint64_t)reg_off + 4u + (uint64_t)reg_cnt * axis_cnt * 6u > store_len) return XF_SFNT_OK;

    uint32_t sub_off = read32(store + 8u + (size_t)outer_idx * 4u);
    if ((uint64_t)sub_off + 6u > store_len) return XF_SFNT_OK;
    uint16_t item_cnt   = read16(store + sub_off);
    uint16_t word_flags = read16(store + sub_off + 2u);
    uint16_t sub_regs   = read16(store + sub_off + 4u);
    if (inner_idx >= item_cnt || (uint64_t)sub_off + 6u + (uint64_t)sub_regs * 2u > store_len) {
        return XF_SFNT_OK;
    }

    bool long_words = (word_flags & 0x8000u) != 0u;
    uint16_t word_cnt = word_flags & 0x7FFFu;
    if (word_cnt > sub_regs) return XF_SFNT_OK;
    uint32_t row_sz = long_words ? ((uint32_t)word_cnt * 4u + (uint32_t)(sub_regs - word_cnt) * 2u)
                                 : ((uint32_t)word_cnt * 2u + (uint32_t)(sub_regs - word_cnt));
    uint64_t row_off = (uint64_t)sub_off + 6u + (uint64_t)sub_regs * 2u + (uint64_t)inner_idx * row_sz;
    if (row_off + row_sz > store_len) return XF_SFNT_OK;

    const uint8_t *rp = store + row_off;
    double acc = 0.0;
    for (uint16_t r = 0; r < sub_regs; ++r) {
        int32_t d = 0;
        if (long_words) {
            if (r < word_cnt) { d = read_i32(rp); rp += 4u; }
            else { d = read_i16(rp); rp += 2u; }
        } else {
            if (r < word_cnt) { d = read_i16(rp); rp += 2u; }
            else { d = (int8_t)*rp++; }
        }
        if (d == 0) continue;
        uint16_t ridx = read16(store + sub_off + 6u + (size_t)r * 2u);
        if (ridx >= reg_cnt) continue;
        const uint8_t *reg = store + reg_off + 4u + (size_t)ridx * axis_cnt * 6u;
        double scalar = 1.0;
        uint16_t lim = axis_cnt < coord_count ? axis_cnt : coord_count;
        for (uint16_t a = 0; a < lim; ++a) {
            int16_t st_c = read_i16(reg + a * 6u);
            int16_t pk_c = read_i16(reg + a * 6u + 2u);
            int16_t en_c = read_i16(reg + a * 6u + 4u);
            int16_t c    = coords[a];
            if (st_c > pk_c || pk_c > en_c) { scalar = 0.0; break; }
            if (st_c < 0 && en_c > 0 && pk_c != 0) { scalar = 0.0; break; }
            if (pk_c == 0 || c == pk_c) continue;
            if (c <= st_c || c >= en_c) { scalar = 0.0; break; }
            if (c < pk_c) scalar *= (double)(c - st_c) / (double)(pk_c - st_c);
            else scalar *= (double)(en_c - c) / (double)(en_c - pk_c);
        }
        acc += (double)d * scalar;
    }
    *out_delta = (int32_t)llround(acc);
    return XF_SFNT_OK;
}

/* --- Lazy cmap Loader & Lookup --- */
static int cmap_rank(uint16_t pid, uint16_t eid, uint16_t fmt) {
    bool is_uni = (pid == 0u) || (pid == 3u && (eid == 10u || eid == 1u || eid == 0u));
    if (!is_uni) return (fmt == 0u || fmt == 6u) ? 1 : 0;
    if (fmt == 12u) return (pid == 3u && eid == 10u) ? 100 : 95;
    if (fmt == 4u)  return (pid == 3u && eid == 1u) ? 80 : ((pid == 0u) ? 75 : 70);
    if (fmt == 6u)  return 40;
    if (fmt == 0u)  return 20;
    return 0;
}

static XF_SfntStatus ensure_cmap(XF_SfntFace *f) {
    if (f->cmap_ready) return XF_SFNT_OK;
    if (f->raw_cff) {
        XF_SfntStatus st = xf_cff_build_raw_cmap(f);
        if (st == XF_SFNT_OK) f->cmap_ready = true;
        return st;
    }
    const uint8_t *data = NULL;
    uint32_t len = 0;
    bool owned = false;
    XF_SfntStatus st = xf_load_table_view(f, XF_TAG('c','m','a','p'), &data, &len, &owned);
    if (st == XF_SFNT_ERR_NOT_FOUND) {
        f->cmap_ready = true;
        return XF_SFNT_OK;
    }
    if (st != XF_SFNT_OK) return st;
    if (len < 4u) { if (owned) xf_face_free(f, (void *)data); return XF_SFNT_ERR_CORRUPT; }

    uint16_t nsub = read16(data + 2);
    if (4u + (uint64_t)nsub * 8u > len) { if (owned) xf_face_free(f, (void *)data); return XF_SFNT_ERR_CORRUPT; }

    int best_rank = 0;
    uint32_t best_off = 0;
    uint16_t best_fmt = 0;
    uint32_t uvs_off = 0;
    for (uint16_t i = 0; i < nsub; ++i) {
        uint16_t pid = read16(data + 4u + i * 8u);
        uint16_t eid = read16(data + 6u + i * 8u);
        uint32_t off = read32(data + 8u + i * 8u);
        if ((uint64_t)off + 4u > len) continue;
        uint16_t fmt = read16(data + off);
        if (fmt == 14u && pid == 0u && eid == 5u) {
            uvs_off = off;
            continue;
        }
        int r = cmap_rank(pid, eid, fmt);
        if (r > best_rank) {
            best_rank = r;
            best_off = off;
            best_fmt = fmt;
        }
    }

    f->cmap_data = data;
    f->cmap_len = len;
    if (owned) f->owned_tables |= XF_TBL_OWN_CMAP;
    f->cmap_sub_off = best_off;
    f->cmap_sub_fmt = best_fmt;
    f->cmap_uvs_off = uvs_off;
    f->cmap_ready = true;
    return XF_SFNT_OK;
}

static uint32_t cmap_nominal_raw(const XF_SfntFace *f, uint32_t cp) {
    if (f->raw_cff) {
        return (cp < 128u && f->raw_cff_ascii_gid[cp] > 0) ? (uint32_t)f->raw_cff_ascii_gid[cp] : 0u;
    }
    if (!f->cmap_data || !f->cmap_sub_off) return 0u;
    const uint8_t *sub = f->cmap_data + f->cmap_sub_off;
    uint32_t rem = f->cmap_len - f->cmap_sub_off;

    if (f->cmap_sub_fmt == 12u) {
        if (rem < 16u) return 0u;
        uint32_t ngroups = read32(sub + 12);
        if (16u + (uint64_t)ngroups * 12u > rem) return 0u;
        uint32_t lo = 0, hi = ngroups;
        while (lo < hi) {
            uint32_t mid = lo + (hi - lo) / 2u;
            const uint8_t *g = sub + 16u + (size_t)mid * 12u;
            uint32_t s = read32(g), e = read32(g + 4);
            if (cp < s) hi = mid;
            else if (cp > e) lo = mid + 1u;
            else {
                uint32_t gid = read32(g + 8) + (cp - s);
                return gid < f->info.num_glyphs ? gid : 0u;
            }
        }
        return 0u;
    }
    if (f->cmap_sub_fmt == 4u) {
        if (cp > 0xFFFFu || rem < 16u) return 0u;
        uint16_t sub_len = read16(sub + 2);
        if (sub_len < 16u || sub_len > rem) return 0u;
        uint16_t seg_cnt = (uint16_t)(read16(sub + 6) / 2u);
        uint32_t iro_base = 16u + (uint32_t)seg_cnt * 6u;
        if (!seg_cnt || iro_base + (uint32_t)seg_cnt * 2u > sub_len) return 0u;

        const uint8_t *end_c   = sub + 14u;
        const uint8_t *start_c = sub + 16u + (size_t)seg_cnt * 2u;
        const uint8_t *delta_c = sub + 16u + (size_t)seg_cnt * 4u;
        const uint8_t *iro_c   = sub + iro_base;

        uint16_t lo = 0, hi = seg_cnt;
        while (lo < hi) {
            uint16_t mid = (uint16_t)(lo + (hi - lo) / 2u);
            uint16_t ec = read16(end_c + (size_t)mid * 2u);
            if (cp > ec) lo = (uint16_t)(mid + 1u);
            else hi = mid;
        }
        if (lo >= seg_cnt) return 0u;
        uint16_t sc = read16(start_c + (size_t)lo * 2u);
        uint16_t ec = read16(end_c + (size_t)lo * 2u);
        if (cp < sc || cp > ec || cp == 0xFFFFu) return 0u;
        uint16_t delta = read16(delta_c + (size_t)lo * 2u);
        uint16_t iro   = read16(iro_c + (size_t)lo * 2u);
        uint16_t gid = 0;
        if (iro == 0u) {
            gid = (uint16_t)(cp + delta);
        } else {
            uint32_t off = iro_base + (uint32_t)lo * 2u + iro + (cp - sc) * 2u;
            if (off + 2u > sub_len) return 0u;
            uint16_t raw = read16(sub + off);
            if (raw == 0u) return 0u;
            gid = (uint16_t)(raw + delta);
        }
        return gid < f->info.num_glyphs ? gid : 0u;
    }
    if (f->cmap_sub_fmt == 6u) {
        if (rem < 10u) return 0u;
        uint16_t first = read16(sub + 6), cnt = read16(sub + 8);
        if (cp < first || cp >= (uint32_t)first + cnt || 10u + (uint32_t)cnt * 2u > rem) return 0u;
        uint16_t gid = read16(sub + 10u + (cp - first) * 2u);
        return gid < f->info.num_glyphs ? gid : 0u;
    }
    if (f->cmap_sub_fmt == 0u) {
        if (cp >= 256u || rem < 6u + 256u) return 0u;
        uint8_t gid = sub[6u + cp];
        return gid < f->info.num_glyphs ? gid : 0u;
    }
    return 0u;
}

static uint32_t read24(const uint8_t *p) {
    return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
}

XF_SfntStatus xf_sfnt_glyph_index(XF_SfntFace *face, uint32_t codepoint,
                                  uint32_t selector, uint32_t *out_gid) {
    if (out_gid) *out_gid = 0u;
    if (!face || !out_gid) return XF_SFNT_ERR_INVALID;
    if (face->filter && !face->filter(face->filter_user, codepoint)) {
        return XF_SFNT_OK;
    }
    XF_SfntStatus st = ensure_cmap(face);
    if (st != XF_SFNT_OK) return st;

    if (selector != 0u) {
        if (!face->cmap_data || !face->cmap_uvs_off) return XF_SFNT_OK;
        const uint8_t *sub = face->cmap_data + face->cmap_uvs_off;
        uint32_t rem = face->cmap_len - face->cmap_uvs_off;
        if (rem < 10u) return XF_SFNT_OK;
        uint32_t nrecs = read32(sub + 6);
        if (10u + (uint64_t)nrecs * 11u > rem) return XF_SFNT_OK;
        for (uint32_t i = 0; i < nrecs; ++i) {
            const uint8_t *r = sub + 10u + (size_t)i * 11u;
            uint32_t vs = read24(r);
            if (vs != selector) continue;
            uint32_t def_off = read32(r + 3);
            uint32_t ndef_off = read32(r + 7);
            if (def_off && (uint64_t)def_off + 4u <= rem) {
                uint32_t nr = read32(sub + def_off);
                if ((uint64_t)def_off + 4u + (uint64_t)nr * 4u <= rem) {
                    for (uint32_t k = 0; k < nr; ++k) {
                        uint32_t sc = read24(sub + def_off + 4u + (size_t)k * 4u);
                        uint8_t add = sub[def_off + 4u + (size_t)k * 4u + 3u];
                        if (codepoint >= sc && codepoint <= sc + add) {
                            *out_gid = cmap_nominal_raw(face, codepoint);
                            return XF_SFNT_OK;
                        }
                    }
                }
            }
            if (ndef_off && (uint64_t)ndef_off + 4u <= rem) {
                uint32_t nm = read32(sub + ndef_off);
                if ((uint64_t)ndef_off + 4u + (uint64_t)nm * 5u <= rem) {
                    uint32_t lo = 0, hi = nm;
                    while (lo < hi) {
                        uint32_t mid = lo + (hi - lo) / 2u;
                        const uint8_t *m = sub + ndef_off + 4u + (size_t)mid * 5u;
                        uint32_t uv = read24(m);
                        if (codepoint < uv) hi = mid;
                        else if (codepoint > uv) lo = mid + 1u;
                        else {
                            uint16_t gid = read16(m + 3);
                            *out_gid = gid < face->info.num_glyphs ? gid : 0u;
                            return XF_SFNT_OK;
                        }
                    }
                }
            }
            break;
        }
        return XF_SFNT_OK;
    }

    if (codepoint < 128u) {
        uint32_t cached = face->ascii_gid_plus1[codepoint];
        if (cached != 0u) {
            *out_gid = cached - 1u;
            return XF_SFNT_OK;
        }
        uint32_t g = cmap_nominal_raw(face, codepoint);
        face->ascii_gid_plus1[codepoint] = g + 1u;
        *out_gid = g;
        return XF_SFNT_OK;
    }
    *out_gid = cmap_nominal_raw(face, codepoint);
    return XF_SFNT_OK;
}

/* --- Lazy hmtx / HVAR & Metrics --- */
static XF_SfntStatus ensure_hmtx(XF_SfntFace *f) {
    if (f->hmtx_ready) return XF_SFNT_OK;
    if (f->raw_cff) {
        f->hmtx_ready = true;
        return XF_SFNT_OK;
    }
    const uint8_t *hmtx = NULL, *hvar = NULL;
    uint32_t hmtx_len = 0, hvar_len = 0;
    bool hmtx_owned = false, hvar_owned = false;
    XF_SfntStatus st = xf_load_table_view(f, XF_TAG('h','m','t','x'), &hmtx, &hmtx_len, &hmtx_owned);
    if (st != XF_SFNT_OK) return st;
    if (f->number_of_hmetrics == 0u || (uint32_t)f->number_of_hmetrics * 4u > hmtx_len) {
        if (hmtx_owned) xf_face_free(f, (void *)hmtx);
        return XF_SFNT_ERR_CORRUPT;
    }
    if (f->axis_count > 0u) {
        XF_SfntStatus hst = xf_load_table_view(f, XF_TAG('H','V','A','R'), &hvar, &hvar_len, &hvar_owned);
        if (hst != XF_SFNT_OK && hst != XF_SFNT_ERR_NOT_FOUND) {
            if (hmtx_owned) xf_face_free(f, (void *)hmtx);
            return hst;
        }
    }
    f->hmtx_data = hmtx;
    f->hmtx_len = hmtx_len;
    if (hmtx_owned) f->owned_tables |= XF_TBL_OWN_HMTX;
    f->hvar_data = hvar;
    f->hvar_len = hvar_len;
    if (hvar_owned) f->owned_tables |= XF_TBL_OWN_HVAR;
    f->hmtx_ready = true;
    return XF_SFNT_OK;
}

static int32_t hvar_advance_delta(const XF_SfntFace *f, uint32_t gid) {
    if (!f->has_active_vars || !f->hvar_data || f->hvar_len < 20u) return 0;
    if (read16(f->hvar_data) != 1u) return 0;
    uint32_t store_off = read32(f->hvar_data + 4);
    uint32_t map_off   = read32(f->hvar_data + 8);
    if (store_off >= f->hvar_len) return 0;

    uint16_t outer = 0, inner = (uint16_t)gid;
    if (map_off > 0u && map_off + 4u <= f->hvar_len) {
        const uint8_t *mp = f->hvar_data + map_off;
        uint32_t rem = f->hvar_len - map_off;
        uint8_t fmt = mp[0];
        uint8_t efmt = mp[1];
        uint32_t map_cnt = (fmt == 0u) ? read16(mp + 2)
                         : ((fmt == 1u && rem >= 6u) ? read32(mp + 2) : 0u);
        uint32_t hdr_sz = (fmt == 0u) ? 4u : 6u;
        uint32_t entry_sz = ((efmt & 0x30u) >> 4) + 1u;
        uint32_t inner_bits = (efmt & 0x0Fu) + 1u;
        if (map_cnt > 0u && (uint64_t)hdr_sz + (uint64_t)map_cnt * entry_sz <= rem) {
            uint32_t idx = gid < map_cnt ? gid : (map_cnt - 1u);
            const uint8_t *ep = mp + hdr_sz + (size_t)idx * entry_sz;
            uint32_t packed = 0;
            for (uint32_t b = 0; b < entry_sz; ++b) packed = (packed << 8) | ep[b];
            outer = (uint16_t)(packed >> inner_bits);
            inner = (uint16_t)(packed & ((1u << inner_bits) - 1u));
        }
    }

    int32_t delta = 0;
    (void)xf_varstore_delta(f->hvar_data + store_off, f->hvar_len - store_off,
                            outer, inner, f->norm_coords, f->axis_count, &delta);
    return delta;
}

XF_SfntStatus xf_sfnt_glyph_advance(XF_SfntFace *face, uint32_t gid, int32_t *out_advance_fu) {
    if (out_advance_fu) *out_advance_fu = 0;
    if (!face || !out_advance_fu || gid >= face->info.num_glyphs) return XF_SFNT_ERR_INVALID;
    if (face->raw_cff) {
        return xf_cff_load_outline(face, gid, NULL, out_advance_fu, true);
    }
    XF_SfntStatus st = ensure_hmtx(face);
    if (st != XF_SFNT_OK) return st;
    uint32_t idx = gid < face->number_of_hmetrics ? gid : (uint32_t)(face->number_of_hmetrics - 1u);
    int32_t adv = (int32_t)read16(face->hmtx_data + (size_t)idx * 4u);
    adv += hvar_advance_delta(face, gid);
    if (adv < 0) adv = 0;
    *out_advance_fu = adv;
    return XF_SFNT_OK;
}

XF_SfntStatus xf_sfnt_glyph_metrics(XF_SfntFace *face, uint32_t gid, int32_t size_26_6,
                                    bool load_bbox, XF_SfntGlyphMetrics *out) {
    if (!face || !out || gid >= face->info.num_glyphs) return XF_SFNT_ERR_INVALID;
    *out = (XF_SfntGlyphMetrics){0};

    int32_t adv_fu = 0;
    XF_SfntStatus st = xf_sfnt_glyph_advance(face, gid, &adv_fu);
    if (st != XF_SFNT_OK) return st;

    int32_t lsb_fu = 0;
    if (!face->raw_cff && face->hmtx_ready && face->hmtx_data) {
        if (gid < face->number_of_hmetrics) {
            lsb_fu = read_i16(face->hmtx_data + (size_t)gid * 4u + 2u);
        } else {
            uint64_t off = (uint64_t)face->number_of_hmetrics * 4u +
                           (uint64_t)(gid - face->number_of_hmetrics) * 2u;
            if (off + 2u <= face->hmtx_len) lsb_fu = read_i16(face->hmtx_data + (size_t)off);
        }
    }
    out->hori_advance = adv_fu;
    out->hori_bearing_x = lsb_fu;

    if (load_bbox) {
        if (face->info.is_cff) {
            XF_SfntOutline o = {0};
            st = xf_cff_load_outline(face, gid, &o, NULL, false);
            if (st != XF_SFNT_OK) return st;
            if (o.has_bounds) {
                out->bbox_xmin = (int32_t)floorf(o.xmin);
                out->bbox_ymin = (int32_t)floorf(o.ymin);
                out->bbox_xmax = (int32_t)ceilf(o.xmax);
                out->bbox_ymax = (int32_t)ceilf(o.ymax);
                out->hori_bearing_x = out->bbox_xmin;
                out->hori_bearing_y = out->bbox_ymax;
                out->width  = out->bbox_xmax - out->bbox_xmin;
                out->height = out->bbox_ymax - out->bbox_ymin;
                out->has_outline = true;
            }
            xf_sfnt_free_outline(face, &o);
        } else if (xf_find_table(face, XF_TAG('g','l','y','f'))) {
            int16_t bb[4] = {0};
            bool empty = true;
            st = xf_glyf_load_bbox(face, gid, bb, &empty);
            if (st != XF_SFNT_OK) return st;
            if (!empty) {
                out->bbox_xmin = bb[0];
                out->bbox_ymin = bb[1];
                out->bbox_xmax = bb[2];
                out->bbox_ymax = bb[3];
                out->hori_bearing_x = bb[0];
                out->hori_bearing_y = bb[3];
                out->width  = (int32_t)bb[2] - (int32_t)bb[0];
                out->height = (int32_t)bb[3] - (int32_t)bb[1];
                out->has_outline = true;
            }
        }
    }

    if (size_26_6 > 0) {
        uint16_t upem = face->info.units_per_em;
        out->hori_advance   = xf_scale_fu_to_26_6(out->hori_advance,   size_26_6, upem);
        out->hori_bearing_x = xf_scale_fu_to_26_6(out->hori_bearing_x, size_26_6, upem);
        out->hori_bearing_y = xf_scale_fu_to_26_6(out->hori_bearing_y, size_26_6, upem);
        out->width          = xf_scale_fu_to_26_6(out->width,          size_26_6, upem);
        out->height         = xf_scale_fu_to_26_6(out->height,         size_26_6, upem);
        out->bbox_xmin      = xf_scale_fu_to_26_6(out->bbox_xmin,      size_26_6, upem);
        out->bbox_ymin      = xf_scale_fu_to_26_6(out->bbox_ymin,      size_26_6, upem);
        out->bbox_xmax      = xf_scale_fu_to_26_6(out->bbox_xmax,      size_26_6, upem);
        out->bbox_ymax      = xf_scale_fu_to_26_6(out->bbox_ymax,      size_26_6, upem);
    }
    return XF_SFNT_OK;
}

XF_SfntStatus xf_sfnt_load_outline_into(XF_SfntFace *face, uint32_t gid, XF_SfntOutline *out) {
    if (!face || !out || gid >= face->info.num_glyphs) return XF_SFNT_ERR_INVALID;
    xf_outline_reset(out);
    if (face->info.is_cff) {
        return xf_cff_load_outline(face, gid, out, NULL, false);
    }
    if (xf_find_table(face, XF_TAG('g','l','y','f'))) {
        return xf_glyf_load_outline(face, gid, out, NULL, NULL);
    }
    return XF_SFNT_ERR_UNSUPPORTED;
}

XF_SfntStatus xf_sfnt_load_outline(XF_SfntFace *face, uint32_t gid, XF_SfntOutline *out) {
    if (!face || !out || gid >= face->info.num_glyphs) return XF_SFNT_ERR_INVALID;
    *out = (XF_SfntOutline){0};
    return xf_sfnt_load_outline_into(face, gid, out);
}

/* --- Legacy 'kern' Format 0 --- */
static XF_SfntStatus ensure_kern(XF_SfntFace *f) {
    if (f->kern_ready) return XF_SFNT_OK;
    if (f->raw_cff || !f->info.has_kerning) {
        f->kern_ready = true;
        return XF_SFNT_OK;
    }
    const uint8_t *data = NULL;
    uint32_t len = 0;
    bool owned = false;
    XF_SfntStatus st = xf_load_table_view(f, XF_TAG('k','e','r','n'), &data, &len, &owned);
    if (st == XF_SFNT_ERR_NOT_FOUND) {
        f->kern_ready = true;
        return XF_SFNT_OK;
    }
    if (st != XF_SFNT_OK) return st;
    f->kern_data = data;
    f->kern_len = len;
    if (owned) f->owned_tables |= XF_TBL_OWN_KERN;
    f->kern_ready = true;
    return XF_SFNT_OK;
}

XF_SfntStatus xf_sfnt_kern_pair(XF_SfntFace *face, uint32_t left_gid, uint32_t right_gid,
                                int32_t size_26_6, int32_t *out_kern) {
    if (out_kern) *out_kern = 0;
    if (!face || !out_kern) return XF_SFNT_ERR_INVALID;
    if (!face->info.has_kerning || left_gid > 0xFFFFu || right_gid > 0xFFFFu) return XF_SFNT_OK;

    XF_SfntStatus st = ensure_kern(face);
    if (st != XF_SFNT_OK) return st;
    if (!face->kern_data || face->kern_len < 18u) return XF_SFNT_OK;

    const uint8_t *d = face->kern_data;
    uint32_t len = face->kern_len;
    uint16_t ver = read16(d);
    if (ver != 0u) return XF_SFNT_OK;
    uint16_t n_tables = read16(d + 2);
    uint32_t pos = 4u;
    uint32_t key = ((uint32_t)left_gid << 16) | (uint32_t)right_gid;
    int32_t total_fu = 0;

    for (uint16_t t = 0; t < n_tables && pos + 14u <= len; ++t) {
        uint16_t sub_len = read16(d + pos + 2);
        uint16_t cov     = read16(d + pos + 4);
        if (sub_len < 14u || pos + sub_len > len) break;
        uint8_t fmt = (uint8_t)(cov >> 8);
        bool horiz = (cov & 0x0001u) != 0u;
        bool cross = (cov & 0x0004u) != 0u;
        bool over  = (cov & 0x0008u) != 0u;
        if (fmt == 0u && horiz && !cross) {
            uint16_t n_pairs = read16(d + pos + 6);
            if (14u + (uint32_t)n_pairs * 6u <= sub_len) {
                const uint8_t *pairs = d + pos + 14u;
                uint16_t lo = 0, hi = n_pairs;
                while (lo < hi) {
                    uint16_t mid = (uint16_t)(lo + (hi - lo) / 2u);
                    uint32_t k = read32(pairs + (size_t)mid * 6u);
                    if (key < k) hi = mid;
                    else if (key > k) lo = (uint16_t)(mid + 1u);
                    else {
                        int16_t v = read_i16(pairs + (size_t)mid * 6u + 4u);
                        if (over) total_fu = v;
                        else total_fu += v;
                        break;
                    }
                }
            }
        }
        pos += sub_len;
    }

    *out_kern = (size_26_6 > 0) ? xf_scale_fu_to_26_6(total_fu, size_26_6, face->info.units_per_em)
                                : total_fu;
    return XF_SFNT_OK;
}

/* --- Horizontal OpenType 'BASE' Table --- */
XF_SfntStatus xf_sfnt_baseline(XF_SfntFace *face, uint32_t baseline_tag, uint32_t script_tag,
                               int32_t size_26_6, int32_t *out_pos_26_6) {
    if (!face || !out_pos_26_6) return XF_SFNT_ERR_INVALID;
    if (!face->base_ready) {
        if (face->raw_cff) {
            face->base_ready = true;
        } else {
            const uint8_t *data = NULL;
            uint32_t len = 0;
            bool owned = false;
            XF_SfntStatus st = xf_load_table_view(face, XF_TAG('B','A','S','E'), &data, &len, &owned);
            if (st != XF_SFNT_OK && st != XF_SFNT_ERR_NOT_FOUND) return st;
            face->base_data = data;
            face->base_len = len;
            if (owned) face->owned_tables |= XF_TBL_OWN_BASE;
            face->base_ready = true;
        }
    }
    if (!face->base_data || face->base_len < 8u) return XF_SFNT_ERR_NOT_FOUND;

    const uint8_t *b = face->base_data;
    uint32_t blen = face->base_len;
    if (read16(b) != 1u) return XF_SFNT_ERR_NOT_FOUND;
    uint16_t h_off = read16(b + 4);
    if (!h_off || (uint32_t)h_off + 4u > blen) return XF_SFNT_ERR_NOT_FOUND;

    const uint8_t *axis = b + h_off;
    uint32_t arem = blen - h_off;
    uint16_t tag_list_off = read16(axis);
    uint16_t scr_list_off = read16(axis + 2);
    if (!tag_list_off || !scr_list_off || tag_list_off + 2u > arem || scr_list_off + 2u > arem) {
        return XF_SFNT_ERR_NOT_FOUND;
    }

    uint16_t tag_cnt = read16(axis + tag_list_off);
    if ((uint32_t)tag_list_off + 2u + (uint32_t)tag_cnt * 4u > arem) return XF_SFNT_ERR_NOT_FOUND;
    int tag_idx = -1;
    for (uint16_t i = 0; i < tag_cnt; ++i) {
        if (read32(axis + tag_list_off + 2u + (size_t)i * 4u) == baseline_tag) {
            tag_idx = (int)i;
            break;
        }
    }
    if (tag_idx < 0) return XF_SFNT_ERR_NOT_FOUND;

    uint16_t scr_cnt = read16(axis + scr_list_off);
    if (!scr_cnt || (uint32_t)scr_list_off + 2u + (uint32_t)scr_cnt * 6u > arem) {
        return XF_SFNT_ERR_NOT_FOUND;
    }
    uint16_t scr_off = 0;
    uint16_t fallback_off = read16(axis + scr_list_off + 6u);
    for (uint16_t i = 0; i < scr_cnt; ++i) {
        uint32_t stg = read32(axis + scr_list_off + 2u + (size_t)i * 6u);
        uint16_t so  = read16(axis + scr_list_off + 6u + (size_t)i * 6u);
        if (stg == script_tag) { scr_off = so; break; }
        if (stg == XF_TAG('D','F','L','T')) fallback_off = so;
    }
    if (!scr_off) scr_off = fallback_off;
    if ((uint32_t)scr_list_off + scr_off + 2u > arem) return XF_SFNT_ERR_NOT_FOUND;

    const uint8_t *bs = axis + scr_list_off + scr_off;
    uint32_t bs_rem = arem - (scr_list_off + scr_off);
    uint16_t bv_off = read16(bs);
    if (!bv_off || (uint32_t)bv_off + 4u > bs_rem) return XF_SFNT_ERR_NOT_FOUND;

    const uint8_t *bv = bs + bv_off;
    uint32_t bv_rem = bs_rem - bv_off;
    uint16_t coord_cnt = read16(bv + 2);
    if ((uint32_t)tag_idx >= coord_cnt || 4u + (uint32_t)coord_cnt * 2u > bv_rem) {
        return XF_SFNT_ERR_NOT_FOUND;
    }
    uint16_t coord_off = read16(bv + 4u + (size_t)tag_idx * 2u);
    if ((uint32_t)coord_off + 4u > bv_rem) return XF_SFNT_ERR_NOT_FOUND;

    int16_t coord_fu = read_i16(bv + coord_off + 2u);
    *out_pos_26_6 = (size_26_6 > 0)
        ? xf_scale_fu_to_26_6(coord_fu, size_26_6, face->info.units_per_em)
        : coord_fu;
    return XF_SFNT_OK;
}
