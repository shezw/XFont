/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "xfont_browser.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#test); exit(1); } } while (0)
static void compare(const char *path, int px, bool layered, bool real) {
    XF_FontSet *set=xf_fonts_create();
    XF_GlyphRun *run=xf_run_create();
    CHECK(set && run && xf_fonts_add_path(set,path,px));
    XF_Style style={.direction=HB_DIRECTION_LTR};
    CHECK(xf_run_shape(run,set,"❤",3,0,3,&style));
    XF_Metrics m=xf_run_metrics(run);
    CHECK(m.count==1 && !m.missing && m.advance_x>0 && m.ascent>0 && m.descent<0);
    XF_Bitmap b;
    CHECK(xf_run_bitmap(run,0,0,0,&b));
    printf("%s %dpx %zux%zu advance=%lld\n",path,px,b.width,b.height,(long long)m.advance_x);
    CHECK(b.format==XF_BGRA && b.pixels && b.width && b.height && b.stride>=b.width*4);
    if (!real) {
        size_t w=(size_t)px*3/5;
        CHECK(m.advance_x==(int64_t)w*64 && b.width==w && b.height==w && b.left==0 && b.top==(int)w);
        for (int pass=0;pass<12;pass++) {
            int palette=layered && pass%2;
            CHECK(xf_run_bitmap(run,0,palette,0,&b));
            for (size_t y=0;y<w;y++) for (size_t x=0;x<w;x++) {
                const uint8_t *p=b.pixels+y*b.stride+x*4;
                if (x<w/2) CHECK(!p[0] && p[1]==255*palette && p[2]==255*(1-palette) && p[3]==255);
                else CHECK(p[0]==128 && !p[1] && !p[2] && p[3]==128);
            }
        }
        CHECK(!xf_run_bitmap(run,0,2,0,&b) && !b.pixels);
        if (layered) {
            CHECK(xf_run_shape(run,set,"e",1,0,1,&style));
            CHECK(xf_run_bitmap(run,0,0,0x112233,&b));
            CHECK(b.format==XF_BGRA && !memcmp(b.pixels,"\x33\x22\x11\xff",4));
        }
    }
    xf_run_destroy(run);
    xf_fonts_destroy(set);
}
int main(int argc,char **argv) {
    CHECK(argc==2 || argc==3);
    for (int i=0;i<2;i++) {
        char path[4096];
        int n=snprintf(path,sizeof path,"%s/%s.ttf",argv[1],i?"bitmap":"layers");
        CHECK(n>0 && (size_t)n<sizeof path);
        for (int px=20;px<=60;px+=20) compare(path,px,!i,false);
    }
    if (argc==3) for (int px=17;px<=57;px+=20) compare(argv[2],px,false,true);
    return 0;
}
