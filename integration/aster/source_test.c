/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "aster/text.h"
#include "test_memory.h"

/* Run unchanged against an original Aster checkout as a peak-memory control. */
int main(int argc,char **argv) {
    CHECK(argc==2);
    FILE *file=fopen(argv[1],"rb");
    CHECK(file && !fseek(file,0,SEEK_END));
    long length=ftell(file);
    CHECK(length>48 && !fseek(file,0,SEEK_SET));
    size_t n=(size_t)length;
    unsigned char *bytes=malloc(n);
    CHECK(bytes && fread(bytes,1,n,file)==n);
    fclose(file);
    TestMemory memory={0};
    Aster *a=test_instance(&memory);
    AsterText *t;
    OK(aster_text_create(a,8192,&t));
    AsterGraphics *g;
    OK(aster_graphics_create(a,ASTER_ROMAN,&g));
    uint32_t id;
    AsterMemoryStats before=aster_memory_stats(a);
    OK(aster_text_add_font_memory(t,bytes,n,NULL,&id));
    AsterMemoryStats after=aster_memory_stats(a);
    printf("input=%zu open_peak=%zu retained=%zu\n",n,after.peak_bytes-before.live_bytes,
           after.live_bytes-before.live_bytes);
#ifdef XFONT_TEST_LIMITS
    AsterFontOptions o={.max_sfnt_bytes=64};
    uint32_t other=0;
    CHECK(aster_text_add_font_memory(t,bytes,n,&o,&other)==ASTER_DENIED);
    CHECK(other==UINT32_MAX && aster_text_font_count(t)==1);
    CHECK(aster_text_add_font_memory(t,bytes,30,NULL,&other)==ASTER_CORRUPT);
    CHECK(aster_text_font_count(t)==1);
#endif
    memset(bytes,0,n);
    free(bytes);
    AsterTextStyle style={.size=32,.fonts=&id,.font_count=1};
    AsterTextLayout *l;
    OK(aster_text_layout(t,"office",6,&style,&l));
    CHECK(aster_text_metrics(l).glyphs==4);
    for (unsigned i=0;i<4;i++) CHECK(aster_text_glyphs(l)[i].glyph);
    CHECK(aster_text_remove_font(t,id)==ASTER_BUSY);
    AsterImage *image;
    float x,y;
    OK(aster_text_image(l,g,(AsterColor){5,10,25,255},&image,&x,&y));
    OK(aster_image_destroy(image));
    aster_text_layout_destroy(l);
    OK(aster_text_remove_font(t,id));
    CHECK(!aster_text_font_count(t));
    aster_text_destroy(t);
    aster_graphics_destroy(g);
    OK(aster_destroy(a));
    CHECK(!memory.bytes && !memory.blocks);
    puts("PASS memory input lifetime, glyphs, raster and release");
    return 0;
}
