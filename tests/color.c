/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "xfont_browser.h"
#if defined(XF_COLRV1) || defined(XF_OTSVG)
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
        XF_Style turned={.direction=HB_DIRECTION_TTB,.orientation=XF_ORIENT_SIDEWAYS};
        CHECK(xf_run_shape(run,set,"❤",3,0,3,&turned));
        CHECK(xf_run_metrics(run).advance_y==-m.advance_x);
        CHECK(xf_run_bitmap(run,0,0,0,&b) && b.format==XF_BGRA);
        CHECK(b.width==w && b.height==w && b.left==0 && b.top==0);
        for (size_t y=0;y<w;y++) for (size_t x=0;x<w;x++) {
            const uint8_t *p=b.pixels+y*b.stride+x*4;
            if (y<w/2) CHECK(!p[0] && !p[1] && p[2]==255 && p[3]==255);
            else CHECK(p[0]==128 && !p[1] && !p[2] && p[3]==128);
        }
        if (layered) {
            CHECK(xf_run_shape(run,set,"e",1,0,1,&style));
            CHECK(xf_run_bitmap(run,0,0,0x112233,&b));
            CHECK(b.format==XF_BGRA && !memcmp(b.pixels,"\x33\x22\x11\xff",4));
        }
    }
    xf_run_destroy(run);
    xf_fonts_destroy(set);
}
#if defined(XF_COLRV1) || defined(XF_OTSVG)
static bool has_paint(hb_face_t *face, uint32_t id, bool svg) {
#ifdef XF_OTSVG
    if (svg) {
        hb_blob_t *data=hb_ot_color_glyph_reference_svg(face,id);
        bool found=hb_blob_get_length(data)>0;
        hb_blob_destroy(data);
        return found;
    }
#endif
#ifdef XF_COLRV1
    return !svg && hb_ot_color_glyph_has_paint(face,id);
#else
    return false;
#endif
}

static void all_paints(const char *path, bool svg) {
    FT_Library ft;
    FT_Face face;
    XF_HB shape;
    CHECK(!FT_Init_FreeType(&ft) && !FT_New_Face(ft,path,0,&face));
    CHECK(!xf_ft_size(face,32*64) && xf_hb_init(&shape,face));
    if (!svg) {
        FT_UInt bread=FT_Get_Char_Index(face,0x1f35e);
        CHECK(bread && xf_ft_paint_font(face,shape.font,bread,8192*64,false,0,0)==FT_Err_Invalid_Pixel_Size);
        CHECK(!xf_ft_paint(face,bread,32*64,false,0,0));
    }
    unsigned total=0,bad=0;
    for (uint32_t i=0;i<(uint32_t)face->num_glyphs;++i) {
        if (!has_paint(hb_font_get_face(shape.font),i,svg)) continue;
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
    printf("%s glyph sweep %u/%u visible\n",svg?"SVG":"COLRv1",total-bad,total);
    CHECK(total && !bad);
    xf_hb_close(&shape);
    FT_Done_Face(face);
    FT_Done_FreeType(ft);
}

#endif

#ifdef XF_COLRV1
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

static void svg_glyphs(const char *dir) {
    char path[4096];
    int n=snprintf(path,sizeof path,"%s/svg.ttf",dir);
    CHECK(n>0 && (size_t)n<sizeof path);
    XF_FontSet *set=xf_fonts_create();
    XF_GlyphRun *run=xf_run_create();
    const char text[]="e❤👩💻";
    XF_Style style={.direction=HB_DIRECTION_LTR};
    CHECK(set && run && xf_fonts_add_path(set,path,40));
    CHECK(xf_run_shape(run,set,text,sizeof(text)-1,0,sizeof(text)-1,&style));
    XF_Metrics m=xf_run_metrics(run);
    CHECK(m.count==4 && !m.missing && m.advance_x==64*24*4);
    XF_Bitmap b;
#ifdef XF_OTSVG
    for (int px=20;px<=60;px+=20) compare(path,px,false,false);
    for (int i=0;i<8;i++) {
        CHECK(xf_run_bitmap(run,0,0,i%2?0xaabbcc:0x112233,&b));
        CHECK(b.format==XF_BGRA && b.width==24 && b.height==24 && b.left==-8 && b.top==28);
        CHECK(!memcmp(b.pixels,i%2?"\xcc\xbb\xaa\xff":"\x33\x22\x11\xff",4));
        CHECK(xf_run_bitmap(run,2,0,0,&b));
        CHECK(b.format==XF_BGRA && b.width==20 && b.height==24 && b.left==0 && b.top==16);
        CHECK(!memcmp(b.pixels,"\x33\x88\x11\xff",4));
    }
    FT_Library ft;
    FT_Face face;
    CHECK(!FT_Init_FreeType(&ft) && !FT_New_Face(ft,path,0,&face));
    CHECK(!xf_ft_size(face,40*64));
    CHECK(xf_ft_paint(face,6,40*64,false,0,0)==FT_Err_Invalid_Pixel_Size);
    CHECK(!xf_ft_paint(face,7,40*64,false,0,0) && face->glyph->bitmap.pixel_mode==FT_PIXEL_MODE_GRAY);
    CHECK(!xf_ft_paint(face,3,40*64,false,0,0) && face->glyph->bitmap.pixel_mode==FT_PIXEL_MODE_BGRA);
    FT_Done_Face(face);
    FT_Done_FreeType(ft);
    puts("SVG gzip layers, foreground, baseline, root viewBox, output and document limits OK");
#else
    CHECK(xf_run_bitmap(run,0,0,0,&b) && b.format==XF_A8 && b.pixels);
#endif
    CHECK(xf_run_bitmap(run,3,0,0,&b) && b.format==XF_A8 && b.pixels);
    xf_run_destroy(run);
    xf_fonts_destroy(set);
    puts("SVG outline fallback OK");
}

int main(int argc,char **argv) {
#ifdef XF_OTSVG
    if (argc==4 && !strcmp(argv[2],"--svg")) {
        all_paints(argv[3],true);
        argc=2;
    }
#endif
#ifdef XF_COLRV1
    if (argc==4 && !strcmp(argv[2],"--noto-colr")) {
        noto_paint(argv[3]);
        all_paints(argv[3],false);
        argc=2;
    }
#endif
    CHECK(argc==2 || argc==3);
    svg_glyphs(argv[1]);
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
