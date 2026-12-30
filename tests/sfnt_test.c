/* XFont | X F O N T | Pure-C11 SFNT, OpenType Shaper & Roman Rasterizer Tests | 2026-12-30
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "xfont_sfnt.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

typedef struct {
    size_t live_bytes;
    size_t blocks;
    size_t calls;
    size_t fail_at;
} TrackedMem;

typedef struct {
    size_t size;
    uint64_t magic;
} MemHdr;

static void *tracked_alloc(void *user, size_t bytes) {
    TrackedMem *m = user;
    ++m->calls;
    if (m->fail_at && m->calls >= m->fail_at) return NULL;
    MemHdr *h = malloc(sizeof(MemHdr) + bytes);
    if (!h) return NULL;
    h->size = bytes;
    h->magic = UINT64_C(0x58464F4E544D454D);
    m->live_bytes += bytes;
    ++m->blocks;
    return (void *)(h + 1);
}

static void tracked_free(void *user, void *ptr) {
    if (!ptr) return;
    TrackedMem *m = user;
    MemHdr *h = ((MemHdr *)ptr) - 1;
    CHECK(h->magic == UINT64_C(0x58464F4E544D454D));
    h->magic = 0;
    CHECK(m->live_bytes >= h->size && m->blocks > 0);
    m->live_bytes -= h->size;
    --m->blocks;
    free(h);
}

static void *tracked_realloc(void *user, void *ptr, size_t old_bytes, size_t new_bytes) {
    (void)old_bytes;
    if (!ptr) return tracked_alloc(user, new_bytes);
    if (!new_bytes) { tracked_free(user, ptr); return NULL; }
    MemHdr *old_h = ((MemHdr *)ptr) - 1;
    CHECK(old_h->magic == UINT64_C(0x58464F4E544D454D));
    void *np = tracked_alloc(user, new_bytes);
    if (!np) return NULL;
    size_t copy = old_h->size < new_bytes ? old_h->size : new_bytes;
    memcpy(np, ptr, copy);
    tracked_free(user, ptr);
    return np;
}

typedef struct {
    const uint8_t *data;
    size_t size;
    size_t reads;
    size_t fail_at;
} FaultStream;

static XF_SfntStatus fault_read_at(void *user, uint64_t offset, void *dst, size_t count, size_t *got) {
    FaultStream *fs = user;
    ++fs->reads;
    if (fs->fail_at && fs->reads >= fs->fail_at) {
        *got = 0;
        return XF_SFNT_ERR_IO;
    }
    if (offset >= fs->size) { *got = 0; return XF_SFNT_OK; }
    size_t avail = fs->size - (size_t)offset;
    size_t n = count < avail ? count : avail;
    memcpy(dst, fs->data + (size_t)offset, n);
    *got = n;
    return XF_SFNT_OK;
}

static uint8_t *load_file(const char *dir, const char *name, size_t *out_size) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    CHECK(sz > 0);
    rewind(fp);
    uint8_t *buf = malloc((size_t)sz);
    CHECK(buf);
    CHECK(fread(buf, 1, (size_t)sz, fp) == (size_t)sz);
    fclose(fp);
    *out_size = (size_t)sz;
    return buf;
}

static void test_unicode(void) {
    CHECK(xf_unicode_is_format_cf(0x200Du));
    CHECK(xf_unicode_is_format_cf(0xFEFFu));
    CHECK(!xf_unicode_is_format_cf('A'));
    CHECK(!xf_unicode_is_format_cf(0x0301u));
    CHECK(xf_unicode_is_mark(0x0301u));
    CHECK(xf_unicode_mirror('(') == ')');
    CHECK(xf_unicode_mirror(']') == '[');
    CHECK(xf_unicode_script_tag('A') == XF_TAG('l','a','t','n'));
    CHECK(xf_unicode_script_tag(0x0645u) == XF_TAG('a','r','a','b'));
    CHECK(xf_unicode_script_tag(0x0928u) == XF_TAG('d','e','v','a'));
    CHECK(xf_unicode_script_tag(0x6C34u) == XF_TAG('h','a','n','i'));

    uint32_t comp = 0;
    CHECK(xf_unicode_compose('e', 0x0301u, &comp) && comp == 0x00E9u);
    CHECK(xf_unicode_compose(0x1100u, 0x1161u, &comp) && comp == 0xAC00u);
    CHECK(xf_unicode_compose(0xAC00u, 0x11A8u, &comp) && comp == 0xAC01u);
}

/* Synthesize the exact raw CFF test programs from Aster's make_cff_stream_fixtures.py. */
static size_t build_cff_index(const uint8_t *const *items, const size_t *lens, size_t count, uint8_t *out) {
    if (!count) { out[0] = 0; out[1] = 0; return 2u; }
    size_t offsets[16];
    offsets[0] = 1u;
    for (size_t i = 0; i < count; ++i) offsets[i + 1] = offsets[i] + lens[i];
    uint8_t width = offsets[count] > 255u ? 2u : 1u;
    size_t p = 0;
    out[p++] = (uint8_t)(count >> 8);
    out[p++] = (uint8_t)(count & 0xFFu);
    out[p++] = width;
    for (size_t i = 0; i <= count; ++i) {
        if (width == 2u) out[p++] = (uint8_t)(offsets[i] >> 8);
        out[p++] = (uint8_t)(offsets[i] & 0xFFu);
    }
    for (size_t i = 0; i < count; ++i) {
        if (lens[i]) memcpy(out + p, items[i], lens[i]);
        p += lens[i];
    }
    return p;
}

static void put_dict_int(uint8_t *dst, int32_t v) {
    dst[0] = 0x1Du;
    dst[1] = (uint8_t)((uint32_t)v >> 24);
    dst[2] = (uint8_t)(((uint32_t)v >> 16) & 0xFFu);
    dst[3] = (uint8_t)(((uint32_t)v >> 8) & 0xFFu);
    dst[4] = (uint8_t)((uint32_t)v & 0xFFu);
}

static size_t build_raw_cff(int kind, uint8_t *out) {
    /* 0=valid, 1=recursive, 2=bad-call, 3=bad-offset */
    uint8_t l0_valid[] = { 239, 139, 5, 32, 29, 11 };
    uint8_t l0_rec[]   = { 32, 10, 11 };
    uint8_t l1[]       = { 39, 139, 5, 139, 39, 5, 11 };
    uint8_t l2[]       = { 239, 239, 5, 14 };
    const uint8_t *l_items[4] = { (kind == 1) ? l0_rec : l0_valid, l1, l2, (const uint8_t *)"" };
    size_t l_lens[4] = { (kind == 1) ? sizeof(l0_rec) : sizeof(l0_valid), sizeof(l1), sizeof(l2), 0 };

    uint8_t g0[] = { 139, 239, 5, 33, 10, 11 };
    const uint8_t *g_items[1] = { g0 };
    size_t g_lens[1] = { sizeof(g0) };

    uint8_t sub_arg = (kind == 2) ? 246u : 32u;
    uint8_t cs0[] = { 14 };
    uint8_t cs1[] = { 0x1C, 0x02, 0x58, 239, 139, 21, sub_arg, 10, 14 };
    uint8_t cs2[] = { 0x1C, 0x02, 0x58, 239, 139, 21, 34, 10, 14 };
    uint8_t cs3[] = { 0x1C, 0x02, 0x58, 239, 139, 21, 35, 10, 239, 239, 5, 14 };
    const uint8_t *cs_items[4] = { cs0, cs1, cs2, cs3 };
    size_t cs_lens[4] = { sizeof(cs0), sizeof(cs1), sizeof(cs2), sizeof(cs3) };

    const uint8_t *nm_items[1] = { (const uint8_t *)"AsterStream" };
    size_t nm_lens[1] = { 11 };

    uint8_t name_idx[64], str_idx[8], gsub_idx[64], cs_idx[128], lsub_idx[128];
    size_t name_sz = build_cff_index(nm_items, nm_lens, 1, name_idx);
    size_t str_sz  = build_cff_index(NULL, NULL, 0, str_idx);
    size_t gsub_sz = build_cff_index(g_items, g_lens, 1, gsub_idx);
    size_t cs_sz   = build_cff_index(cs_items, cs_lens, 4, cs_idx);
    size_t lsub_sz = build_cff_index(l_items, l_lens, 4, lsub_idx);
    if (kind == 3) lsub_idx[4] = 250u;

    uint8_t charset[7] = { 0, 0, 34, 0, 35, 0, 36 };
    uint8_t priv[6];
    put_dict_int(priv, 6);
    priv[5] = 0x13u;

    size_t top_idx_sz = 3u + 2u + 23u;
    int32_t start = (int32_t)(4u + name_sz + top_idx_sz + str_sz + gsub_sz);
    uint8_t top_dict[23];
    put_dict_int(top_dict, start);
    top_dict[5] = 0x0Fu;
    put_dict_int(top_dict + 6, start + (int32_t)sizeof(charset));
    top_dict[11] = 0x11u;
    put_dict_int(top_dict + 12, (int32_t)sizeof(priv));
    put_dict_int(top_dict + 17, start + (int32_t)sizeof(charset) + (int32_t)cs_sz);
    top_dict[22] = 0x12u;

    const uint8_t *td_items[1] = { top_dict };
    size_t td_lens[1] = { sizeof(top_dict) };
    uint8_t top_idx[64];
    size_t actual_top_sz = build_cff_index(td_items, td_lens, 1, top_idx);
    CHECK(actual_top_sz == top_idx_sz);

    size_t p = 0;
    memcpy(out + p, "\x01\x00\x04\x04", 4); p += 4;
    memcpy(out + p, name_idx, name_sz); p += name_sz;
    memcpy(out + p, top_idx, actual_top_sz); p += actual_top_sz;
    memcpy(out + p, str_idx, str_sz); p += str_sz;
    memcpy(out + p, gsub_idx, gsub_sz); p += gsub_sz;
    memcpy(out + p, charset, sizeof(charset)); p += sizeof(charset);
    memcpy(out + p, cs_idx, cs_sz); p += cs_sz;
    memcpy(out + p, priv, sizeof(priv)); p += sizeof(priv);
    memcpy(out + p, lsub_idx, lsub_sz); p += lsub_sz;
    if (kind == 3) { memset(out + p, 0, 300); p += 300; }
    return p;
}

static void test_raw_cff_programs(XF_SfntAlloc *alloc, TrackedMem *mem) {
    for (int kind = 0; kind < 4; ++kind) {
        uint8_t cff[1024];
        size_t len = build_raw_cff(kind, cff);
        XF_SfntStream stream = { .size = len, .memory = cff };
        XF_SfntFace *face = NULL;
        CHECK(xf_sfnt_open(&stream, 0, 0, alloc, NULL, &face) == XF_SFNT_OK);
        uint32_t gid_a = 0, gid_c = 0;
        CHECK(xf_sfnt_glyph_index(face, 'A', 0, &gid_a) == XF_SFNT_OK && gid_a == 1u);
        CHECK(xf_sfnt_glyph_index(face, 'C', 0, &gid_c) == XF_SFNT_OK && gid_c == 3u);

        XF_SfntBitmap bm = {0};
        XF_SfntStatus st_a = xf_sfnt_render_glyph(face, gid_a, 24 * 64, 0, 0, false, &bm);
        if (kind == 0) {
            CHECK(st_a == XF_SFNT_OK && bm.width > 0 && bm.height > 0);
            xf_sfnt_free_bitmap(face, &bm);
        } else {
            CHECK(st_a == XF_SFNT_ERR_CORRUPT && bm.pixels == NULL);
        }
        CHECK(xf_sfnt_render_glyph(face, gid_c, 24 * 64, 0, 0, false, &bm) == XF_SFNT_OK);
        CHECK(bm.width > 0 && bm.height > 0);
        xf_sfnt_free_bitmap(face, &bm);
        xf_sfnt_close(face);
        CHECK(mem->live_bytes == 0 && mem->blocks == 0);
    }
}

int main(int argc, char **argv) {
    test_unicode();

    TrackedMem mem = {0};
    XF_SfntAlloc alloc = {
        .user = &mem,
        .alloc = tracked_alloc,
        .realloc_fn = tracked_realloc,
        .free_fn = tracked_free
    };

    test_raw_cff_programs(&alloc, &mem);

    if (argc < 3) {
        puts("PASS: XFont pure-C11 Unicode + raw CFF tests (no font fixture paths provided)");
        return 0;
    }
    const char *fonts_dir = argv[1];
    const char *icons_dir = argv[2];

    size_t latin_sz = 0, arab_sz = 0, deva_sz = 0, cjk_sz = 0, ittf_sz = 0, iotf_sz = 0;
    uint8_t *latin_b = load_file(fonts_dir, "NotoSans-Regular.ttf", &latin_sz);
    uint8_t *arab_b  = load_file(fonts_dir, "NotoNaskhArabic-Regular.ttf", &arab_sz);
    uint8_t *deva_b  = load_file(fonts_dir, "NotoSansDevanagari-Regular.ttf", &deva_sz);
    uint8_t *cjk_b   = load_file(fonts_dir, "NotoSansCJKsc-Regular.otf", &cjk_sz);
    uint8_t *ittf_b  = load_file(icons_dir, "AsterIcons.ttf", &ittf_sz);
    uint8_t *iotf_b  = load_file(icons_dir, "AsterIcons.otf", &iotf_sz);
    if (!latin_b || !arab_b || !deva_b || !cjk_b || !ittf_b || !iotf_b) {
        free(latin_b); free(arab_b); free(deva_b); free(cjk_b); free(ittf_b); free(iotf_b);
        puts("PASS: XFont pure-C11 Unicode + raw CFF tests (optional font fixtures not present)");
        return 0;
    }

    /* 1. NotoSans-Regular.ttf: metrics, NFC, ffi ligature, AV AV kerning, Roman raster. */
    {
        XF_SfntStream s = { .size = latin_sz, .memory = latin_b };
        XF_SfntFace *f = NULL;
        CHECK(xf_sfnt_open(&s, 0, 0, &alloc, NULL, &f) == XF_SFNT_OK);
        XF_SfntFaceInfo info;
        xf_sfnt_info(f, &info);
        CHECK(info.units_per_em == 1000 && info.ascender == 1069 && info.descender == -293);
        CHECK(info.os2_sx_height == 536 && info.os2_s_cap_height == 714);

        const uint32_t e_comp[] = { 0x00E9u };
        const uint32_t e_comb[] = { 'e', 0x0301u };
        XF_ShapedGlyph *g1 = NULL, *g2 = NULL;
        size_t n1 = 0, n2 = 0;
        CHECK(xf_sfnt_shape32(f, 24*64, e_comp, 1, 0, 1, false, XF_TAG('l','a','t','n'), "en", 0, NULL, 0, &g1, &n1) == XF_SFNT_OK);
        CHECK(xf_sfnt_shape32(f, 24*64, e_comb, 2, 0, 2, false, XF_TAG('l','a','t','n'), "en", 0, NULL, 0, &g2, &n2) == XF_SFNT_OK);
        CHECK(n1 == 1 && n2 == 1 && g1[0].glyph_id == g2[0].glyph_id && g1[0].x_advance == g2[0].x_advance);
        xf_sfnt_free_shaped(f, g1);
        xf_sfnt_free_shaped(f, g2);

        const uint32_t ffi[] = { 'f', 'f', 'i' };
        CHECK(xf_sfnt_shape32(f, 24*64, ffi, 3, 0, 3, false, XF_TAG('l','a','t','n'), "en", 0, NULL, 0, &g1, &n1) == XF_SFNT_OK);
        CHECK(n1 == 1 && g1[0].cluster == 0);
        xf_sfnt_free_shaped(f, g1);

        const uint32_t av[] = { 'A', 'V', ' ', 'A', 'V' };
        CHECK(xf_sfnt_shape32(f, 16*64, av, 5, 0, 5, false, XF_TAG('l','a','t','n'), "en", 0, NULL, 0, &g1, &n1) == XF_SFNT_OK);
        CHECK(n1 == 5);
        int32_t total_av = 0;
        for (size_t i = 0; i < n1; ++i) total_av += g1[i].x_advance;
        CHECK(total_av < 2761); /* Fits inside 43.140625px = 2761/64 */
        xf_sfnt_free_shaped(f, g1);

        uint32_t gid_a = 0;
        CHECK(xf_sfnt_glyph_index(f, 'A', 0, &gid_a) == XF_SFNT_OK && gid_a != 0);
        XF_SfntBitmap bm_norm = {0}, bm_bold = {0};
        CHECK(xf_sfnt_render_glyph(f, gid_a, 24*64, 0, 0, false, &bm_norm) == XF_SFNT_OK);
        CHECK(xf_sfnt_render_glyph(f, gid_a, 24*64, 48, 0, false, &bm_bold) == XF_SFNT_OK);
        CHECK(bm_norm.width > 0 && bm_bold.width >= bm_norm.width);
        size_t sum_norm = 0, sum_bold = 0;
        for (size_t i = 0; i < (size_t)bm_norm.width * bm_norm.height; ++i) sum_norm += bm_norm.pixels[i];
        for (size_t i = 0; i < (size_t)bm_bold.width * bm_bold.height; ++i) sum_bold += bm_bold.pixels[i];
        CHECK(sum_bold > sum_norm);
        xf_sfnt_free_bitmap(f, &bm_norm);
        xf_sfnt_free_bitmap(f, &bm_bold);
        xf_sfnt_close(f);
    }

    /* 2. NotoNaskhArabic-Regular.ttf: full vs split-span RTL joining. */
    {
        XF_SfntStream s = { .size = arab_sz, .memory = arab_b };
        XF_SfntFace *f = NULL;
        CHECK(xf_sfnt_open(&s, 0, 0, &alloc, NULL, &f) == XF_SFNT_OK);
        const uint32_t marhaba[5] = { 0x0645u, 0x0631u, 0x062Du, 0x0628u, 0x0627u };
        XF_ShapedGlyph *whole = NULL, *part0 = NULL, *part1 = NULL;
        size_t nw = 0, np0 = 0, np1 = 0;
        CHECK(xf_sfnt_shape32(f, 24*64, marhaba, 5, 0, 5, true, XF_TAG('a','r','a','b'), "ar", 0, NULL, 0, &whole, &nw) == XF_SFNT_OK);
        CHECK(nw == 5 && whole[0].cluster == 4 && whole[4].cluster == 0);
        CHECK(xf_sfnt_shape32(f, 24*64, marhaba, 5, 0, 2, true, XF_TAG('a','r','a','b'), "ar", 0, NULL, 0, &part0, &np0) == XF_SFNT_OK);
        CHECK(xf_sfnt_shape32(f, 24*64, marhaba, 5, 2, 3, true, XF_TAG('a','r','a','b'), "ar", 0, NULL, 0, &part1, &np1) == XF_SFNT_OK);
        CHECK(np0 == 2 && np1 == 3);
        /* Visual RTL of [0..5) is [part1(4,3,2), part0(1,0)]. */
        CHECK(part1[0].glyph_id == whole[0].glyph_id &&
              part1[1].glyph_id == whole[1].glyph_id &&
              part1[2].glyph_id == whole[2].glyph_id &&
              part0[0].glyph_id == whole[3].glyph_id &&
              part0[1].glyph_id == whole[4].glyph_id);
        xf_sfnt_free_shaped(f, whole);
        xf_sfnt_free_shaped(f, part0);
        xf_sfnt_free_shaped(f, part1);
        xf_sfnt_close(f);
    }

    /* 3. NotoSansDevanagari-Regular.ttf: Namaste & Kssa. */
    {
        XF_SfntStream s = { .size = deva_sz, .memory = deva_b };
        XF_SfntFace *f = NULL;
        CHECK(xf_sfnt_open(&s, 0, 0, &alloc, NULL, &f) == XF_SFNT_OK);
        const uint32_t namaste[6] = { 0x0928u, 0x092Eu, 0x0938u, 0x094Du, 0x0924u, 0x0947u };
        XF_ShapedGlyph *g = NULL;
        size_t n = 0;
        CHECK(xf_sfnt_shape32(f, 24*64, namaste, 6, 0, 6, false, XF_TAG('d','e','v','a'), "hi", 0, NULL, 0, &g, &n) == XF_SFNT_OK);
        CHECK(n > 0 && n < 6);
        xf_sfnt_free_shaped(f, g);

        const uint32_t kssa[3] = { 0x0915u, 0x094Du, 0x0937u };
        CHECK(xf_sfnt_shape32(f, 24*64, kssa, 3, 0, 3, false, XF_TAG('d','e','v','a'), "hi", 0, NULL, 0, &g, &n) == XF_SFNT_OK);
        CHECK(n == 1 && g[0].cluster == 0);
        xf_sfnt_free_shaped(f, g);
        xf_sfnt_close(f);
    }

    /* 4. NotoSansCJKsc-Regular.otf: CID CFF FDSelect + Roman raster + BASE table. */
    {
        XF_SfntStream s = { .size = cjk_sz, .memory = cjk_b };
        XF_SfntFace *f = NULL;
        CHECK(xf_sfnt_open(&s, 0, 0, &alloc, NULL, &f) == XF_SFNT_OK);
        uint32_t gid_water = 0, gid_dragon = 0;
        CHECK(xf_sfnt_glyph_index(f, 0x6C34u, 0, &gid_water) == XF_SFNT_OK && gid_water != 0);
        int32_t adv_fu = 0;
        CHECK(xf_sfnt_glyph_advance(f, gid_water, &adv_fu) == XF_SFNT_OK && adv_fu == 1000);
        CHECK(xf_sfnt_glyph_index(f, 0x9F8Du, 0, &gid_dragon) == XF_SFNT_OK && gid_dragon != 0);
        XF_SfntBitmap bm = {0};
        CHECK(xf_sfnt_render_glyph(f, gid_dragon, 24*64, 0, 0, false, &bm) == XF_SFNT_OK);
        CHECK(bm.width >= 18 && bm.height >= 18 && bm.pixels != NULL);
        xf_sfnt_free_bitmap(f, &bm);

        int32_t ideo_base = 0;
        CHECK(xf_sfnt_baseline(f, XF_TAG('i','d','e','o'), XF_TAG('h','a','n','i'), 24*64, &ideo_base) == XF_SFNT_OK);
        CHECK(ideo_base < 0);
        xf_sfnt_close(f);
    }

    /* 5. AsterIcons TTF vs OTF parity + exhaustive OOM & I/O fault injection! */
    {
        const uint8_t *bufs[2] = { ittf_b, iotf_b };
        size_t sizes[2] = { ittf_sz, iotf_sz };
        for (int face_i = 0; face_i < 2; ++face_i) {
            /* Cold shaping I/O fault recovery. */
            size_t req_reads = 0;
            const uint32_t home[4] = { 'h', 'o', 'm', 'e' };
            for (size_t fail = 0; !fail || fail <= req_reads; ++fail) {
                FaultStream fs = { .data = bufs[face_i], .size = sizes[face_i] };
                XF_SfntStream strm = { .user = &fs, .size = sizes[face_i], .read_at = fault_read_at };
                XF_SfntFace *f = NULL;
                CHECK(xf_sfnt_open(&strm, 0, 0, &alloc, NULL, &f) == XF_SFNT_OK);
                size_t start_r = fs.reads;
                if (fail) fs.fail_at = start_r + fail;
                XF_ShapedGlyph *g = NULL;
                size_t n = 0;
                XF_SfntStatus st = xf_sfnt_shape32(f, 24*64, home, 4, 0, 4, false, XF_TAG('l','a','t','n'), "en", 0, NULL, 0, &g, &n);
                bool injected = fail && fs.reads >= fs.fail_at;
                fs.fail_at = 0;
                if (!fail) req_reads = fs.reads - start_r;
                CHECK(st == (injected ? XF_SFNT_ERR_IO : XF_SFNT_OK));
                xf_sfnt_free_shaped(f, g);
                /* Retry cleanly on same face! */
                CHECK(xf_sfnt_shape32(f, 24*64, home, 4, 0, 4, false, XF_TAG('l','a','t','n'), "en", 0, NULL, 0, &g, &n) == XF_SFNT_OK);
                CHECK(n == 1 && g[0].glyph_id == 2u && g[0].x_advance == 24 * 64);
                xf_sfnt_free_shaped(f, g);
                xf_sfnt_close(f);
                CHECK(mem.live_bytes == 0 && mem.blocks == 0);
            }
            CHECK(req_reads > 0);

            /* Cold shaping OOM fault recovery. */
            size_t req_allocs = 0;
            for (size_t fail = 0; !fail || fail <= req_allocs; ++fail) {
                FaultStream fs = { .data = bufs[face_i], .size = sizes[face_i] };
                XF_SfntStream strm = { .user = &fs, .size = sizes[face_i], .read_at = fault_read_at };
                XF_SfntFace *f = NULL;
                CHECK(xf_sfnt_open(&strm, 0, 0, &alloc, NULL, &f) == XF_SFNT_OK);
                size_t start_c = mem.calls;
                if (fail) mem.fail_at = start_c + fail;
                XF_ShapedGlyph *g = NULL;
                size_t n = 0;
                XF_SfntStatus st = xf_sfnt_shape32(f, 24*64, home, 4, 0, 4, false, XF_TAG('l','a','t','n'), "en", 0, NULL, 0, &g, &n);
                bool injected = fail && mem.calls >= mem.fail_at;
                mem.fail_at = 0;
                if (!fail) req_allocs = mem.calls - start_c;
                CHECK(st == (injected ? XF_SFNT_ERR_NOMEM : XF_SFNT_OK));
                xf_sfnt_free_shaped(f, g);
                CHECK(xf_sfnt_shape32(f, 24*64, home, 4, 0, 4, false, XF_TAG('l','a','t','n'), "en", 0, NULL, 0, &g, &n) == XF_SFNT_OK);
                CHECK(n == 1 && g[0].glyph_id == 2u);
                xf_sfnt_free_shaped(f, g);
                xf_sfnt_close(f);
                CHECK(mem.live_bytes == 0 && mem.blocks == 0);
            }
            CHECK(req_allocs > 0);
        }
    }

    CHECK(mem.live_bytes == 0 && mem.blocks == 0);
    free(latin_b); free(arab_b); free(deva_b); free(cjk_b); free(ittf_b); free(iotf_b);
    puts("PASS: XFont pure-C11 SFNT, OpenType GDEF/GSUB/GPOS shaper, Roman rasterizer, and fault recovery");
    return 0;
}
