/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "xfont_browser.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#test); exit(1); } } while (0)
typedef struct { unsigned char *bytes; size_t n, reads; bool fail; } Source;

static Source input(const char *dir, const char *name) {
    char path[4096];
    int len=snprintf(path,sizeof path,"%s/%s",dir,name);
    CHECK(len>0 && (size_t)len<sizeof path);
    FILE *fp=fopen(path,"rb");
    CHECK(fp && !fseek(fp,0,SEEK_END));
    long n=ftell(fp);
    CHECK(n>0 && !fseek(fp,0,SEEK_SET));
    Source s={.n=(size_t)n,.bytes=malloc((size_t)n)};
    CHECK(s.bytes && fread(s.bytes,1,s.n,fp)==s.n);
    fclose(fp);
    return s;
}
static size_t read_chunk(void *ctx,uint64_t off,void *dst,size_t n) {
    Source *s=ctx;
    ++s->reads;
    if (s->fail || off>s->n || n>s->n-off) return 0;
    size_t got=n<7?n:7;
    memcpy(dst,s->bytes+off,got);
    return got;
}

static int width(XF_GlyphRun *r, XF_FontSet *set, const char *text) {
    XF_Style style={.direction=HB_DIRECTION_LTR};
    CHECK(xf_run_shape(r,set,text,strlen(text),0,strlen(text),&style));
    CHECK(!xf_run_metrics(r).missing && xf_run_metrics(r).count==1);
    return (int)xf_run_metrics(r).advance_x;
}

static void woff2_header(const char *dir,const char *name) {
    Source w=input(dir,name);
    XF_SourceInfo h;
    CHECK(w.n>=48 && xf_font_header(w.bytes,48,w.n,0,&h)==XF_SOURCE_OK);
    CHECK(h.container==XF_WOFF2 && h.sfnt_bytes>1);
    uint64_t decoded=h.sfnt_bytes;
    CHECK(xf_font_header(w.bytes,48,w.n,decoded-1,&h)==XF_SOURCE_LIMIT);
    CHECK(xf_font_header(w.bytes,48,w.n,decoded,&h)==XF_SOURCE_OK && h.sfnt_bytes==decoded);
    CHECK(xf_font_header(w.bytes,47,w.n,0,&h)==XF_SOURCE_INVALID);
    CHECK(xf_font_header(w.bytes,48,w.n-1,0,&h)==XF_SOURCE_INVALID);
    free(w.bytes);
}

int main(int argc, char **argv) {
    CHECK(argc==3 || argc==4);
    XF_Limits limits={.input_bytes=2*1024*1024,.sfnt_bytes=2*1024*1024,.freetype_bytes=512*1024};
    Source vf=input(argv[1],"variable.ttf");
    XF_Face *face=NULL;
    CHECK(xf_face_memory(&face,vf.bytes,vf.n,(XF_Limits){.input_bytes=vf.n-1})==XF_SOURCE_LIMIT && !face);
    CHECK(xf_face_memory(&face,vf.bytes,vf.n,(XF_Limits){.freetype_bytes=8})==XF_SOURCE_LIMIT && !face);
    CHECK(xf_face_memory(&face,vf.bytes,7,limits)==XF_SOURCE_INVALID && !face);
    CHECK(xf_face_memory(&face,vf.bytes,vf.n,limits)==XF_SOURCE_OK);
    XF_FontSet *light=xf_fonts_create(), *heavy=xf_fonts_create();
    XF_GlyphRun *a=xf_run_create(), *b=xf_run_create();
    hb_variation_t axis;
    CHECK(hb_variation_from_string("wght=100",-1,&axis));
    XF_FontSpec spec={.size_26_6=40*64,.variations=&axis,.count=1};
    CHECK(xf_fonts_add_face(light,face,&spec)==XF_SOURCE_OK);
    axis.value=2000;
    CHECK(xf_fonts_add_face(heavy,face,&spec)==XF_SOURCE_OK);
    axis.value=NAN;
    CHECK(xf_fonts_add_face(light,face,&spec)==XF_SOURCE_INVALID);
    CHECK(xf_face_usage(face).instances==2 && !xf_face_close(face));
    int w1=width(a,light,"e"),w2=width(b,heavy,"e");
    CHECK(abs(w1-16*64)<=2 && abs(w2-28*64)<=2);
    XF_Glyph thin,thick;
    for (int i=0;i<80;i++) {
        CHECK(xf_run_raster(b,0,&thick) && xf_run_raster(a,0,&thin));
        CHECK(thick.width>thin.width && width(b,heavy,"e")==w2 && width(a,light,"e")==w1);
    }
    XF_FaceUsage stats=xf_face_usage(face);
    CHECK(stats.current<=stats.peak && stats.peak<=limits.freetype_bytes);
    printf("VF advances %d/%d, mask widths %zu/%zu, FT peak %zu\n",w1,w2,thin.width,thick.width,stats.peak);
    xf_fonts_destroy(light);
    CHECK(!xf_face_close(face));
    xf_fonts_destroy(heavy);
    CHECK(xf_face_close(face));
    free(vf.bytes);

    Source pair=input(argv[1],"pair.ttc");
    XF_Stream stream={pair.n,&pair,read_chunk};
    pair.fail=true;
    CHECK(xf_face_stream(&face,stream,limits)==XF_SOURCE_IO && !face);
    pair.fail=false;
    CHECK(xf_face_stream(&face,stream,limits)==XF_SOURCE_OK);
    XF_FontSet *set=xf_fonts_create();
    spec=(XF_FontSpec){.index=2,.size_26_6=20*64};
    CHECK(xf_fonts_add_face(set,face,&spec)==XF_SOURCE_INVALID);
    spec.index=1;
    pair.fail=true;
    CHECK(xf_fonts_add_face(set,face,&spec)==XF_SOURCE_IO && !xf_face_usage(face).instances);
    pair.fail=false;
    CHECK(xf_fonts_add_face(set,face,&spec)==XF_SOURCE_OK);
    CHECK(width(a,set,"❤️")>0 && xf_run_at(a,0)->id==10);
    CHECK(xf_face_usage(face).bytes_read && pair.reads>10);
    xf_fonts_destroy(set);
    CHECK(xf_face_close(face));
    free(pair.bytes);

    Source font=input(argv[2],"NotoSans-Regular.ttf");
    stream=(XF_Stream){font.n,&font,read_chunk};
    CHECK(xf_face_stream(&face,stream,limits)==XF_SOURCE_OK);
    set=xf_fonts_create();spec.index=0;
    CHECK(xf_fonts_add_face(set,face,&spec)==XF_SOURCE_OK);
    CHECK(xf_face_usage(face).bytes_read<font.n);
    font.fail=true;
    XF_Style en={.direction=HB_DIRECTION_LTR};
    CHECK(!xf_run_shape(a,set,"office",6,0,6,&en));
    CHECK(!xf_run_metrics(a).count);
    xf_fonts_destroy(set);
    CHECK(xf_face_close(face));
    free(font.bytes);
    if(argc==4)woff2_header(argv[1],argv[3]);
    else woff2_header(argv[2],"AsterIcons-ttf.woff2");
    xf_run_destroy(a);xf_run_destroy(b);
    puts("Font ownership, budgets, short reads, failed reads, collection and container checks passed");
    return 0;
}
