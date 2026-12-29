/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "aster/text.h"
#include "test_memory.h"
#include <string.h>

/* A caret request bypasses the short-run cache. Compare that independent
 * shape to both the cold and warm paths with the layout cache disabled. */
static void replay(AsterText *t,uint32_t font,const char *text,float size,
                   size_t count,bool cacheable,bool marks) {
    aster_text_trim_cache(t);
    AsterTextStyle style={.size=size,.fonts=&font,.font_count=1,.caret_mapping=true};
    AsterTextLayout *ref;
    OK(aster_text_layout(t,text,strlen(text),&style,&ref));
    AsterTextMetrics m=aster_text_metrics(ref);
    CHECK(m.glyphs==count && !aster_text_cache_usage(t).shape_entries);
    const AsterGlyph *a=aster_text_glyphs(ref);
    if(marks)CHECK(count>1 && a[1].y!=a[0].y && a[1].x!=a[0].x+a[0].advance);
    if(size>=1024)CHECK(a[0].advance>=512);
    style.caret_mapping=false;
    for(int pass=0;pass<2;++pass) {
        AsterTextLayout *l;
        OK(aster_text_layout(t,text,strlen(text),&style,&l));
        AsterTextMetrics actual=aster_text_metrics(l);
        CHECK(actual.glyphs==count && actual.width==m.width && actual.height==m.height);
        const AsterGlyph *b=aster_text_glyphs(l);
        for(size_t i=0;i<count;++i){
            CHECK(a[i].glyph==b[i].glyph && a[i].cluster==b[i].cluster && a[i].font==b[i].font);
            CHECK(a[i].x==b[i].x && a[i].y==b[i].y && a[i].advance==b[i].advance);
        }
        CHECK(aster_text_cache_usage(t).shape_entries==(size_t)cacheable);
        aster_text_layout_destroy(l);
    }
    aster_text_layout_destroy(ref);
}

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
    uint32_t latin;
    OK(aster_text_add_font(t,"NotoSans-Regular.ttf",&latin));
    replay(t,latin,"xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx",32,32,true,false);
    replay(t,latin,"q\xcc\xa3\xcc\x83" "xxxxxxxxxxxxx",32,16,true,true);
    replay(t,latin,"q\xcc\xa3\xcc\x83" "xxxxxxxxxxxxxx",32,17,false,true);
    replay(t,latin,"W",1024,1,false,false);
    aster_text_destroy(t);
    aster_graphics_destroy(g);
    OK(aster_destroy(a));
    CHECK(!memory.bytes && !memory.blocks);
    printf("PASS cache isolation, OOM, live layout, UTF-8 keys, shape table %zu bytes\n",u.shape_capacity_bytes);
    return 0;
}
