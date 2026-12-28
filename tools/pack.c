// XFP1 writer. One UTF-8 run per line, one face / ppem / language per pack.
#include "xfont_hb.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char *key;
    uint8_t *positions;
    uint16_t count, rtl;
    int32_t advance;
} Label;

static void fail(const char *why) {
    fprintf(stderr, "xfont-pack: %s\n", why);
    exit(1);
}

static void *allocate(size_t n) {
    void *p = calloc(n ? n : 1, 1);
    if (!p) fail("out of memory");
    return p;
}

static void put16(uint8_t *p, unsigned x) {
    if (x > UINT16_MAX) fail("field exceeds 16 bits");
    p[0] = (uint8_t)x;
    p[1] = (uint8_t)(x >> 8);
}

static void signed16(uint8_t *p, long x) {
    if (x < INT16_MIN || x > INT16_MAX) fail("metric outside XFP1 range");
    put16(p, (uint16_t)x);
}

static void put32(uint8_t *p, uint32_t x) {
    put16(p, x & 65535);
    put16(p+2, x >> 16);
}

static int by_key(const void *a, const void *b) {
    return strcmp(((const Label *)a)->key, ((const Label *)b)->key);
}

static void add(Label *labels, size_t *count, const char *s, size_t n) {
    if (!n) return;
    if (n > UINT16_MAX || *count == UINT16_MAX) fail("too many lines or line too long");
    Label *r = &labels[(*count)++];
    r->key = allocate(n+1);
    memcpy(r->key, s, n);
}

static size_t read_labels(const char *path, Label *labels, const char *cells) {
    FILE *in = fopen(path,"rb");
    if (!in) fail("cannot open input");
    size_t count = 0, n = 0;
    char line[65536];
    int c;
    while ((c = fgetc(in)) != EOF) {
        if (c == '\n') {
            if (n && line[n-1] == '\r') --n;
            add(labels, &count, line, n);
            n = 0;
        } else {
            if (!c || n == sizeof line) fail("NUL or oversized line");
            line[n++] = (char)c;
        }
    }
    if (ferror(in)) fail("cannot read input");
    fclose(in);
    add(labels, &count, line, n);
    for (; *cells; ++cells) {
        if (*cells < 32 || *cells > 126) fail("cells must be printable ASCII");
        add(labels, &count, cells, 1);
    }
    if (!count) fail("empty pack");
    qsort(labels, count, sizeof *labels, by_key);
    size_t used = 0;
    for (size_t i=0; i<count; ++i) {
        if (used && !strcmp(labels[used-1].key, labels[i].key)) free(labels[i].key);
        else labels[used++] = labels[i];
    }
    return used;
}

// Reject malformed UTF-8 before shaping. HarfBuzz otherwise substitutes U+FFFD.
static void check_utf8(const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        unsigned a = *p++;
        if (a < 128) continue;
        if (a < 194 || a > 244 || (a == 224 && *p < 160) || (a == 237 && *p >= 160) ||
            (a == 240 && *p < 144) || (a == 244 && *p >= 144)) fail("invalid UTF-8");
        for (int i = a < 224 ? 1 : a < 240 ? 2 : 3; i; --i)
            if ((*p++ & 192) != 128) fail("invalid UTF-8");
    }
}

int main(int argc, char **argv) {
    if (argc < 5 || argc > 7)
        fail("usage: xfont-pack FONT PX LINES.txt OUTPUT.xfp [LANG [ASCII_CELLS]]");
    char *end;
    long size = strtol(argv[2], &end, 10);
    if (*end || size < 1 || size > 256) fail("expected pixel size 1..256");
    Label *labels = allocate(UINT16_MAX * sizeof *labels);
    size_t count = read_labels(argv[3], labels, argc > 6 ? argv[6] : "");
    FT_Library lib;
    FT_Face face;
    XF_HB ctx;
    if (FT_Init_FreeType(&lib) || FT_New_Face(lib, argv[1], 0, &face) ||
        FT_Select_Charmap(face, FT_ENCODING_UNICODE) ||
        FT_Set_Pixel_Sizes(face, 0, (unsigned)size) || !xf_hb_init(&ctx, face))
        fail("cannot initialize font");
    hb_segment_properties_t props = HB_SEGMENT_PROPERTIES_DEFAULT;
    props.language = hb_language_from_string(argc > 5 ? argv[5] : "und", -1);
    uint16_t *slots = allocate(65536 * sizeof *slots);
    XF_Glyph *glyphs = allocate(UINT16_MAX * sizeof *glyphs);
    unsigned unique = 0;
    uint64_t total = 24 + 16*count, pixels = 0;
    size_t placed = 0;
    for (size_t i=0; i<count; ++i) {
        Label *r = &labels[i];
        check_utf8(r->key);
        if (!xf_hb_shape(&ctx, r->key, strlen(r->key), &props, NULL, 0)) fail("shaping failed");
        unsigned n;
        const hb_glyph_info_t *info = hb_buffer_get_glyph_infos(ctx.buffer, &n);
        const hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(ctx.buffer, NULL);
        if (!n || n > 32767) fail("expected 1..32767 glyphs per run");
        r->count = (uint16_t)n;
        r->rtl = hb_buffer_get_direction(ctx.buffer) == HB_DIRECTION_RTL;
        r->positions = allocate(n*10);
        placed += n;
        total += strlen(r->key) + n*10;
        for (unsigned j=0; j<n; ++j) {
            unsigned id = info[j].codepoint;
            if (!id || id > UINT16_MAX) {
                fprintf(stderr, "missing or unsupported glyph at byte %u in %s\n",info[j].cluster,r->key);
                return 1;
            }
            if (!slots[id]) {
                XF_Glyph *g = &glyphs[unique];
                if (!xf_hb_raster(&ctx,id,g) || g->width > UINT16_MAX || g->height > UINT16_MAX)
                    fail("cannot render A8 glyph");
                size_t area = g->width*g->height;
                pixels += area;
                total += 16 + area;
                if (total > UINT32_MAX || total > SIZE_MAX) fail("pack too large");
                uint8_t *copy = allocate(area);
                if (area) memcpy(copy, g->mask, area);
                g->mask = copy;
                slots[id] = (uint16_t)++unique;
            }
            uint8_t *p = r->positions + j*10;
            put16(p, slots[id]-1);
            put16(p+2, info[j].cluster);
            if (pos[j].y_advance) fail("vertical advance not supported");
            signed16(p+4, pos[j].x_advance);
            signed16(p+6, pos[j].x_offset);
            signed16(p+8, pos[j].y_offset);
            r->advance += pos[j].x_advance;
        }
    }
    if (total > UINT32_MAX || total > SIZE_MAX) fail("pack too large");
    uint8_t *b = allocate((size_t)total);
    memcpy(b,"XFP1",4);
    put32(b+4,(uint32_t)total);
    put16(b+8,(unsigned)size);
    put16(b+10,(unsigned)count);
    put16(b+12,unique);
    FT_Size_Metrics metrics = face->size->metrics;
    signed16(b+16,metrics.ascender);
    signed16(b+18,metrics.descender);
    signed16(b+20,metrics.height);
    size_t next = 24 + 16*(count+unique);
    for (size_t i=0; i<count; ++i) {
        Label *r = &labels[i];
        uint8_t *p = b+24+i*16;
        size_t len = strlen(r->key);
        put32(p,(uint32_t)next);
        put16(p+4,(unsigned)len);
        put16(p+6,r->count | (r->rtl<<15));
        memcpy(b+next,r->key,len);
        next += len;
        put32(p+8,(uint32_t)next);
        put32(p+12,(uint32_t)r->advance);
        memcpy(b+next,r->positions,10*r->count);
        next += 10*r->count;
        free(r->positions);
        free(r->key);
    }
    for (unsigned i=0; i<unique; ++i) {
        XF_Glyph g = glyphs[i];
        uint8_t *p = b+24+(count+i)*16;
        put16(p,g.id);
        put16(p+2,(unsigned)g.width);
        put16(p+4,(unsigned)g.height);
        signed16(p+6,g.left);
        signed16(p+8,g.top);
        put32(p+12,(uint32_t)next);
        memcpy(b+next,g.mask,g.width*g.height);
        next += g.width*g.height;
        free((void *)g.mask);
    }
    XF_Font check;
    if (next != total || !xf_open(&check,b,next)) fail("internal validation failed");
    FILE *out = fopen(argv[4],"wb");
    if (!out || fwrite(b,1,next,out) != next || fclose(out)) fail("cannot write output");
    printf("%s: %zu runs, %zu placements, %u masks (%llu A8 bytes), %zu B\n",
           argv[4],count,placed,unique,(unsigned long long)pixels,next);
    xf_hb_close(&ctx);
    FT_Done_Face(face);
    FT_Done_FreeType(lib);
    free(b);
    free(labels);
    free(glyphs);
    free(slots);
    return 0;
}
