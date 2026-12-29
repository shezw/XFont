/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "aster/text.h"
#include "test_memory.h"
#include <string.h>

int main(int argc,char **argv) {
    CHECK(argc==2);
    TestMemory memory={0};
    Aster *a=test_instance(&memory);
    OK(aster_mount(a,argv[1]));
    AsterGraphics *g;
    OK(aster_graphics_create(a,ASTER_ROMAN,&g));
    AsterText *t;
    OK(aster_text_create(a,65536,&t));
    OK(aster_text_add_font(t,"NotoSansCJKsc-Regular.otf",NULL));
    OK(aster_text_cache_limit(t,ASTER_TEXT_CACHE_LAYOUT,32768));
    OK(aster_text_cache_limit(t,ASTER_TEXT_CACHE_STREAM,24576));
    AsterTextStyle style={.size=32,.language="zh-Hans"};
    const char *text="地址深圳";
    AsterTextLayout *l;
    OK(aster_text_layout(t,text,strlen(text),&style,&l));
    CHECK(aster_text_metrics(l).glyphs==4);
    for (unsigned i=0;i<4;i++) CHECK(aster_text_glyphs(l)[i].cluster==3*i);
    AsterTextCacheUsage u=aster_text_cache_usage(t);
    CHECK(u.shape_entries && u.shape_capacity_bytes && u.layout_bytes && u.layout_bytes<=32768);
    CHECK(u.stream_bytes && u.stream_bytes<=24576 && !u.glyph_bytes);
    AsterImage *image;
    float x,y;
    OK(aster_text_image(l,g,(AsterColor){1,2,3,255},&image,&x,&y));
    OK(aster_image_destroy(image));
    AsterTextCacheUsage drawn=aster_text_cache_usage(t);
    CHECK(drawn.glyph_bytes && drawn.glyph_bytes<=drawn.glyph_limit);
    OK(aster_text_cache_limit(t,ASTER_TEXT_CACHE_GLYPHS,0));
    AsterTextCacheUsage after=aster_text_cache_usage(t);
    CHECK(!after.glyph_bytes && after.layout_bytes==u.layout_bytes && after.stream_bytes==u.stream_bytes);
    OK(aster_text_cache_limit(t,ASTER_TEXT_CACHE_LAYOUT,0));
    CHECK(!aster_text_cache_usage(t).layout_bytes && aster_text_metrics(l).glyphs==4);
    OK(aster_text_cache_limit(t,ASTER_TEXT_CACHE_STREAM,0));
    CHECK(!aster_text_cache_usage(t).stream_bytes);
    memory.fail_at=memory.calls+1;
    CHECK(aster_text_cache_limit(t,ASTER_TEXT_CACHE_STREAM,16384)==ASTER_NOMEM);
    memory.fail_at=0;
    CHECK(!aster_text_cache_usage(t).stream_bytes);
    OK(aster_text_image(l,g,(AsterColor){3,2,1,255},&image,&x,&y));
    OK(aster_image_destroy(image));
    CHECK(!aster_text_cache_usage(t).glyph_bytes);
    aster_text_layout_destroy(l);
    aster_text_trim_cache(t);
    CHECK(!aster_text_cache_usage(t).shape_entries);
    aster_text_destroy(t);
    aster_graphics_destroy(g);
    OK(aster_destroy(a));
    CHECK(!memory.bytes && !memory.blocks);
    printf("PASS cache isolation, OOM, live layout, UTF-8 keys, shape table %zu bytes\n",u.shape_capacity_bytes);
    return 0;
}
