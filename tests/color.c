/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "xfont_browser.h"
#ifdef XF_COLRV1
#include "xfont_color.h"
#include <hb-ot.h>
#endif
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
#ifdef XF_COLRV1
static void all_paints(const char *path) {
    FT_Library ft;
    FT_Face face;
    XF_HB shape;
    CHECK(!FT_Init_FreeType(&ft) && !FT_New_Face(ft,path,0,&face));
    CHECK(!xf_ft_size(face,32*64) && xf_hb_init(&shape,face));
    FT_UInt bread=FT_Get_Char_Index(face,0x1f35e);
    CHECK(bread && xf_ft_paint_font(face,shape.font,bread,8192*64,false,0,0)==FT_Err_Invalid_Pixel_Size);
    CHECK(!xf_ft_paint(face,bread,32*64,false,0,0));
    unsigned total=0,bad=0;
    for (uint32_t i=0;i<(uint32_t)face->num_glyphs;++i) {
        if (!hb_ot_color_glyph_has_paint(hb_font_get_face(shape.font),i)) continue;
        total++;
        FT_Error error=xf_ft_paint_font(face,shape.font,i,32*64,false,0,0);
        FT_Bitmap *b=&face->glyph->bitmap;
        if (error || !b->buffer || !b->rows || !b->width || b->pixel_mode!=FT_PIXEL_MODE_BGRA) {
            if (++bad<=8) fprintf(stderr,"glyph %u failed, FT error %d\n",i,error);
            continue;
        }
        unsigned visible=0;
        for (size_t y=0;y<b->rows;++y) for (size_t x=0;x<b->width;++x) {
            const uint8_t *p=b->buffer+y*b->pitch+x*4;
            CHECK(p[0]<=p[3] && p[1]<=p[3] && p[2]<=p[3]);
            visible+=p[3]>0;
        }
        if (!visible && ++bad<=8) fprintf(stderr,"glyph %u empty\n",i);
    }
    printf("COLRv1 glyph sweep %u/%u visible\n",total-bad,total);
    CHECK(total && !bad);
    xf_hb_close(&shape);
    FT_Done_Face(face);
    FT_Done_FreeType(ft);
}

static void noto_paint(const char *path) {
    const char text[]="🍞🚙🥐🧅🥦";
    for (int px=16;px<=64;px*=2) {
        XF_FontSet *set=xf_fonts_create();
        XF_GlyphRun *run=xf_run_create();
        CHECK(set && run && xf_fonts_add_path(set,path,px));
        XF_Style style={.direction=HB_DIRECTION_LTR};
        CHECK(xf_run_shape(run,set,text,sizeof(text)-1,0,sizeof(text)-1,&style));
        XF_Metrics m=xf_run_metrics(run);
        CHECK(m.count==5 && m.missing==0 && m.advance_x>0);
        for (unsigned i=0;i<5;i++) {
            XF_Bitmap b;
            CHECK(xf_run_bitmap(run,i,0,0,&b) && b.format==XF_BGRA && b.pixels);
            size_t colored=0;
            for (size_t y=0;y<b.height;y++) for (size_t x=0;x<b.width;x++) {
                const uint8_t *p=b.pixels+y*b.stride+x*4;
                CHECK(p[0]<=p[3] && p[1]<=p[3] && p[2]<=p[3]);
                colored+=p[0]!=p[1] || p[1]!=p[2];
            }
            CHECK(colored>(size_t)px*px/8);
        }
        printf("Noto COLRv1 %dpx, 5 premultiplied color glyphs OK\n",px);
        xf_run_destroy(run);
        xf_fonts_destroy(set);
    }
}

static void paint_graph(const char *dir, int px) {
    char path[4096];
    int n=snprintf(path,sizeof path,"%s/paint.ttf",dir);
    CHECK(n>0 && (size_t)n<sizeof path);
    XF_FontSet *set=xf_fonts_create();
    XF_GlyphRun *run=xf_run_create();
    CHECK(set && run && xf_fonts_add_path(set,path,px));
    XF_Style style={.direction=HB_DIRECTION_LTR};
    CHECK(xf_run_shape(run,set,"❤e",4,0,4,&style));
    XF_Bitmap b;
    size_t side=(size_t)px*3/5;
    for (unsigned i=0;i<8;i++) {
        CHECK(xf_run_bitmap(run,0,i%2,0,&b));
        CHECK(b.format==XF_BGRA && b.pixels && b.left==0 && b.top==(int)side);
        CHECK(b.width==side && b.height==side && b.stride>=side*4);
        const uint8_t *l=b.pixels+side/2*b.stride, *r=l+4*(side-1);
        unsigned primary=i%2?1:2;
        CHECK(l[primary]>220 && l[0]<28 && l[3]>240);
        CHECK(!r[3-primary] && r[primary]<28 && r[0]>110 && r[3]<150);
        for (size_t j=1;j<side;j++) {
            const uint8_t *a=l+(j-1)*4,*p=a+4;
            CHECK(p[0]>=a[0] && p[primary]<a[primary] && p[3]<=a[3]);
            CHECK(p[0]<=p[3] && p[primary]<=p[3]);
        }
        CHECK(xf_run_bitmap(run,1,0,0x112233,&b));
        CHECK(b.width==side && b.height==side && b.left==-px/5 && b.top==px*7/10);
        CHECK(b.format==XF_BGRA && !memcmp(b.pixels,"\x33\x22\x11\xff",4));
    }
    CHECK(!xf_run_bitmap(run,0,2,0,&b) && !b.pixels);
    /* The color line runs upward in design units. Row zero must be blue. */
    CHECK(xf_run_shape(run,set,"💻",4,0,4,&style));
    CHECK(xf_run_bitmap(run,0,0,0,&b) && b.height==side && b.width==side);
    CHECK(b.pixels[0]>110 && b.pixels[2]<28);
    CHECK(b.pixels[(side-1)*b.stride+2]>220);
    xf_run_destroy(run);
    xf_fonts_destroy(set);
    printf("COLRv1 %dpx gradient, palette, translation and foreground OK\n",px);
}
#endif

int main(int argc,char **argv) {
#ifdef XF_COLRV1
    if (argc==4 && !strcmp(argv[2],"--noto-colr")) {
        noto_paint(argv[3]);
        all_paints(argv[3]);
        argc=2;
    }
#endif
    CHECK(argc==2 || argc==3);
    for (int i=0;i<2;i++) {
        char path[4096];
        int n=snprintf(path,sizeof path,"%s/%s.ttf",argv[1],i?"bitmap":"layers");
        CHECK(n>0 && (size_t)n<sizeof path);
        for (int px=20;px<=60;px+=20) compare(path,px,!i,false);
    }
    if (argc==3) for (int px=17;px<=57;px+=20) compare(argv[2],px,false,true);
#ifdef XF_COLRV1
    for (int px=20;px<=60;px+=20) paint_graph(argv[1],px);
#endif
    return 0;
}
