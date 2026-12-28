// Usage: xfont-check font.ttf labels.txt labels.xfp lang [--bench]
#include "xfont_hb.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while (0)
typedef struct { char *s; size_t n; } Query;

static uint8_t *load(const char *path, XF_Font *font) {
    FILE *file = fopen(path,"rb");
    CHECK(file && fseek(file,0,SEEK_END)==0);
    long length = ftell(file);
    CHECK(length > 0 && length < 32*1024*1024);
    size_t n = (size_t)length;
    uint8_t *data = malloc(n+1);
    rewind(file);
    CHECK(data && fread(data+1,1,n,file)==n);
    fclose(file);
    CHECK(xf_open(font,data+1,n)); // deliberately unaligned
    return data;
}

static size_t compare(const XF_Font *font, FT_Face face, hb_font_t *hb, hb_buffer_t *b,
                      hb_language_t lang, Query q) {
    hb_buffer_reset(b);
    hb_buffer_set_language(b,lang);
    hb_buffer_set_flags(b, HB_BUFFER_FLAG_BOT | HB_BUFFER_FLAG_EOT);
    hb_buffer_add_utf8(b,q.s,(int)q.n,0,(int)q.n);
    hb_buffer_guess_segment_properties(b);
    hb_shape(hb,b,NULL,0);
    CHECK(hb_buffer_allocation_successful(b));
    unsigned n;
    const hb_glyph_info_t *info = hb_buffer_get_glyph_infos(b,&n);
    const hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(b,NULL);
    XF_Run r;
    CHECK(xf_lookup(font,q.s,q.n,&r) && r.count==n);
    CHECK(r.rtl == (hb_buffer_get_direction(b)==HB_DIRECTION_RTL));
    if (!strcmp(q.s,"office")) CHECK(n < q.n); // includes a ligature in the Noto test font
    if (!strcmp(q.s,"سلام")) CHECK(r.rtl && info[0].cluster > info[n-1].cluster);
    int32_t advance = 0;
    XF_Glyph g;
    for (unsigned i=0; i<n; ++i) {
        CHECK(xf_glyph(&r,i,&g));
        CHECK(g.id==info[i].codepoint && g.cluster==info[i].cluster);
        CHECK(g.advance==pos[i].x_advance && !pos[i].y_advance &&
              g.offset_x==pos[i].x_offset && g.offset_y==pos[i].y_offset);
        advance += g.advance;
        CHECK(!FT_Load_Glyph(face,g.id,FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP));
        FT_GlyphSlot s = face->glyph;
        CHECK(!FT_Render_Glyph(s,FT_RENDER_MODE_NORMAL));
        CHECK(s->bitmap_left==g.left && s->bitmap_top==g.top &&
              s->bitmap.width==g.width && s->bitmap.rows==g.height);
        for (size_t y=0; y<g.height && g.width; ++y)
            CHECK(!memcmp(g.mask+g.width*y,s->bitmap.buffer+s->bitmap.pitch*y,g.width));
    }
    CHECK(r.advance==advance && !xf_glyph(&r,n,&g));
    return n;
}

static double sample(const XF_Font *font, XF_HB *hb, const hb_segment_properties_t *props,
                     Query *queries, unsigned count, unsigned loops, uint32_t *checksum) {
    uint32_t sum = 0;
    clock_t start = clock();
    for (unsigned i=0; i<loops; ++i) {
        Query q = queries[i%count];
        if (font) {
            XF_Run r;
            CHECK(xf_lookup(font,q.s,q.n,&r));
            for (size_t j=0; j<r.count; ++j) {
                XF_Glyph g;
                CHECK(xf_glyph(&r,j,&g));
                sum += g.id + g.cluster + g.advance + g.offset_x + g.offset_y;
            }
        } else {
            CHECK(xf_hb_shape(hb,q.s,q.n,props,NULL,0));
            unsigned n;
            const hb_glyph_info_t *info = hb_buffer_get_glyph_infos(hb->buffer,&n);
            const hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(hb->buffer,NULL);
            for (unsigned j=0; j<n; ++j)
                sum += info[j].codepoint + info[j].cluster + pos[j].x_advance + pos[j].x_offset + pos[j].y_offset;
        }
    }
    *checksum = sum;
    return 1e9*(clock()-start)/CLOCKS_PER_SEC/loops;
}

static int by_time(const void *a,const void *b) {
    double x=*(const double *)a, y=*(const double *)b;
    return (x>y)-(x<y);
}

static void benchmark(const XF_Font *font, XF_HB *hb, hb_language_t lang, Query *q, unsigned count) {
    hb_segment_properties_t props = HB_SEGMENT_PROPERTIES_DEFAULT;
    props.language = lang;
    double times[2][7];
    for (int k=-1; k<7; ++k) {
        uint32_t sums[2];
        for (int i=0; i<2; ++i) {
            int j = (i+k+1)%2;
            double ns = sample(j ? font : NULL, hb, &props, q, count,
                               k<0 ? 2000 : 20000, &sums[j]);
            if (k>=0) times[j][k]=ns;
        }
        CHECK(sums[0]==sums[1]);
    }
    for (int j=0; j<2; ++j) qsort(times[j],7,sizeof(double),by_time);
    printf("  ns/run (median)  live %.1f  packed %.1f  ratio %.2fx\n",
           times[0][3], times[1][3], times[0][3]/times[1][3]);
}

int main(int argc, char **argv) {
    CHECK(argc==5 || (argc==6 && !strcmp(argv[5],"--bench")));
    XF_Font font;
    uint8_t *data = load(argv[3],&font);
    XF_Run run;
    CHECK(!xf_lookup(&font,"",0,&run) && !xf_lookup(&font,"not in pack",11,&run));
    FT_Library lib;
    FT_Face face;
    CHECK(!FT_Init_FreeType(&lib) && !FT_New_Face(lib,argv[1],0,&face));
    CHECK(!FT_Select_Charmap(face,FT_ENCODING_UNICODE) &&
          !FT_Set_Pixel_Sizes(face,0,(unsigned)font.size));
    CHECK(face->size->metrics.ascender==font.ascent && face->size->metrics.descender==font.descent &&
          face->size->metrics.height==font.line_height);
    hb_font_t *hb = hb_ft_font_create_referenced(face);
    hb_ft_font_set_load_flags(hb,FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP);
    hb_buffer_t *b = hb_buffer_create();
    hb_language_t lang = hb_language_from_string(argv[4],-1);
    FILE *lines = fopen(argv[2],"rb");
    CHECK(lines);
    Query q[256];
    unsigned count = 0;
    size_t glyphs = 0;
    char line[65538];
    while (fgets(line,sizeof line,lines)) {
        size_t n = strcspn(line,"\r\n");
        if (!n) continue;
        CHECK(count < 256);
        line[n]=0;
        q[count]=(Query){malloc(n+1),n};
        CHECK(q[count].s);
        memcpy(q[count].s,line,n+1);
        glyphs += compare(&font,face,hb,b,lang,q[count]);
        count++;
    }
    CHECK(count && !ferror(lines));
    fclose(lines);
    printf("%s: %u runs, %zu glyphs and A8 masks match HarfBuzz %s + FreeType\n",
           argv[4],count,glyphs,hb_version_string());
    XF_HB live;
    CHECK(xf_hb_init(&live, face));
    CHECK(xf_hb_shape(&live,q[0].s,q[0].n,NULL,NULL,0));
    hb_segment_properties_t props = HB_SEGMENT_PROPERTIES_DEFAULT;
    props.direction = HB_DIRECTION_TTB;
    CHECK(!xf_hb_shape(&live,q[0].s,q[0].n,&props,NULL,0));
    if (argc==6) benchmark(&font,&live,lang,q,count);
    xf_hb_close(&live);
    hb_buffer_destroy(b);
    hb_font_destroy(hb);
    FT_Done_Face(face);
    FT_Done_FreeType(lib);
    for (unsigned i=0; i<count; ++i) free(q[i].s);
    free(data);
    return 0;
}
