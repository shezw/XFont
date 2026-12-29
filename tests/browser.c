/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "xfont_browser.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#test); exit(1); } } while (0)

static void add(XF_FontSet *set, const char *dir, const char *name) {
    char path[4096];
    int n=snprintf(path,sizeof path,"%s/%s",dir,name);
    CHECK(n>0 && (size_t)n<sizeof path && xf_fonts_add_path(set,path,36));
}

static void check_stops(XF_GlyphRun *r, const char *text, const char *stops, bool reverse) {
    int64_t last=reverse?INT64_MAX:INT64_MIN;
    CHECK(strlen(stops)==strlen(text)+1);
    for (uint32_t i=0;i<=strlen(text);i++) {
        int64_t at;
        uint32_t byte;
        bool valid=xf_run_caret(r,i,&at);
        CHECK(valid==(stops[i]=='1'));
        if (!valid) continue;
        CHECK(reverse?at<last:at>last);
        CHECK(xf_run_hit(r,at,&byte) && byte==i);
        last=at;
    }
}

static void mixed_vertical(XF_FontSet *set) {
    XF_GlyphRun *h=xf_run_create(), *v=xf_run_create();
    XF_Style latin={.direction=HB_DIRECTION_LTR};
    XF_Style column={.direction=HB_DIRECTION_TTB,.orientation=XF_ORIENT_MIXED};
    CHECK(h && v && xf_run_shape(h,set,"office",6,0,6,&latin));
    const char line[]="中office、文";
    CHECK(xf_run_shape(v,set,line,15,0,15,&column));
    CHECK(!xf_run_metrics(v).missing && xf_run_metrics(v).count==7 && !xf_run_metrics(v).advance_x);
    CHECK(!(xf_run_at(v,0)->flags&XF_SIDEWAYS) && !(xf_run_at(v,5)->flags&XF_SIDEWAYS));
    CHECK(!(xf_run_at(v,6)->flags&XF_SIDEWAYS));
    check_stops(v,line,"1001111111001001",false);
    int64_t origin=0;
    CHECK(xf_run_caret(v,3,&origin));
    for (uint32_t i=0;i<=6;i++) {
        int64_t a,b;
        CHECK(xf_run_caret(h,i,&a) && xf_run_caret(v,i+3,&b) && b==origin+a);
    }
    for (unsigned i=0;i<4;i++) {
        const XF_Position *a=xf_run_at(h,i), *b=xf_run_at(v,i+1);
        CHECK(a && b && a->id==b->id && b->start==3+a->start && b->end==3+a->end);
        CHECK((b->flags&XF_SIDEWAYS) && b->advance_y==-a->advance_x && b->offset_y==-a->offset_x);
        XF_Bitmap source,rotated;
        CHECK(xf_run_bitmap(h,i,0,0,&source) && source.format==XF_A8);
        size_t n=source.stride*source.height;
        uint8_t *snapshot=malloc(n);
        CHECK(snapshot && n);
        memcpy(snapshot,source.pixels,n);
        CHECK(xf_run_bitmap(v,i+1,0,0,&rotated) && rotated.format==XF_A8);
        CHECK(rotated.height==source.width && rotated.width==source.height &&
              rotated.left==source.top-(int)source.height && rotated.top==-source.left);
        for (size_t y=0;y<source.height;y++) for (size_t x=0;x<source.width;x++)
            CHECK(snapshot[y*source.stride+x]==rotated.pixels[x*rotated.stride+source.height-1-y]);
        XF_Glyph g;
        CHECK(xf_run_raster(v,i+1,&g) && g.width==source.height && g.height==source.width);
        for (size_t y=0;y<source.height;y++) for (size_t x=0;x<source.width;x++)
            CHECK(snapshot[y*source.stride+x]==g.mask[x*g.width+source.height-1-y]);
        free(snapshot);
    }
    CHECK(xf_run_shape(v,set,line,15,3,6,&column));
    CHECK(xf_run_metrics(v).advance_y==-xf_run_metrics(h).advance_x && xf_run_at(v,1)->start==4);
    /* Punctuation following a sideways run must still receive the CJK
     * vertical substitutions. Compare against a native upright run. */
    XF_Style upright={.direction=HB_DIRECTION_TTB};
    const char pair[]="AV、。文";
    CHECK(xf_run_shape(v,set,pair,sizeof pair-1,0,sizeof pair-1,&column));
    CHECK(xf_run_metrics(v).count==5 && xf_run_shape(h,set,"、。文",9,0,9,&upright));
    for (unsigned i=0;i<3;i++) {
        const XF_Position *a=xf_run_at(h,i), *b=xf_run_at(v,i+2);
        CHECK(a && b && !(b->flags&XF_SIDEWAYS) && a->face==b->face && a->id==b->id);
        CHECK(a->advance_y==b->advance_y && a->offset_x==b->offset_x && a->offset_y==b->offset_y);
    }
    CHECK(xf_run_shape(h,set,"AV",2,0,2,&latin));
    for (unsigned i=0;i<2;i++) {
        const XF_Position *a=xf_run_at(h,i), *b=xf_run_at(v,i);
        CHECK(a && b && b->id==a->id && b->advance_y==-a->advance_x && b->offset_y==-a->offset_x);
    }
    const char accented[]="e\xcc\x81";
    CHECK(xf_run_shape(v,set,accented,3,0,3,&column));
    CHECK((xf_run_at(v,0)->flags&XF_SIDEWAYS) && xf_run_at(v,0)->end==3);
    const char keycap[]="1\xef\xb8\x8f\xe2\x83\xa3";
    CHECK(xf_run_shape(v,set,keycap,7,0,7,&column));
    for (size_t k=0;k<xf_run_metrics(v).count;k++) CHECK(!(xf_run_at(v,k)->flags&XF_SIDEWAYS));
    column.direction=HB_DIRECTION_BTT;
    latin.direction=HB_DIRECTION_RTL;
    CHECK(xf_run_shape(h,set,"سلام",8,0,8,&latin));
    CHECK(xf_run_shape(v,set,"سلام",8,0,8,&column));
    CHECK(xf_run_metrics(v).advance_y==-xf_run_metrics(h).advance_x &&
          xf_run_metrics(v).count==xf_run_metrics(h).count);
    for (size_t i=0;i<xf_run_metrics(v).count;i++)
        CHECK(xf_run_at(h,i)->id==xf_run_at(v,i)->id && (xf_run_at(v,i)->flags&XF_SIDEWAYS));
    check_stops(v,"سلام","101010101",true);
    column.direction=HB_DIRECTION_TTB;
    column.orientation=XF_ORIENT_SIDEWAYS;
    CHECK(xf_run_shape(v,set,"文",3,0,3,&column) && (xf_run_at(v,0)->flags&XF_SIDEWAYS));
    column.direction=HB_DIRECTION_LTR;
    CHECK(!xf_run_shape(v,set,"a",1,0,1,&column));
    column.direction=HB_DIRECTION_TTB;
    column.orientation=255;
    CHECK(!xf_run_shape(v,set,"a",1,0,1,&column) && !xf_run_metrics(v).count);
    XF_Glyph invalid={.width=2,.mask=(const uint8_t *)"x"};
    CHECK(!xf_run_raster(v,0,&invalid) && !invalid.width && !invalid.mask);
    xf_run_destroy(h);
    xf_run_destroy(v);
    puts("Vertical mixed orientation, ligatures, exact masks, enclosing marks and RTL carets OK");
}

static void compare_to_hb(XF_GlyphRun *r, XF_HB *font, const char *str, hb_direction_t dir,
                          hb_script_t script, const char *lang, uint32_t face) {
    hb_segment_properties_t props={dir,script,hb_language_from_string(lang,-1),NULL,NULL};
    CHECK(xf_hb_shape(font,str,strlen(str),&props,NULL,0));
    unsigned n=0;
    hb_glyph_info_t *i=hb_buffer_get_glyph_infos(font->buffer,&n);
    hb_glyph_position_t *p=hb_buffer_get_glyph_positions(font->buffer,NULL);
    CHECK(n==xf_run_metrics(r).count);
    for (unsigned j=0;j<n;j++) {
        const XF_Position *g=xf_run_at(r,j);
        CHECK(g && g->face==face && g->id==i[j].codepoint && g->start==i[j].cluster);
        CHECK(g->end>g->start && g->end<=strlen(str));
        CHECK(g->advance_x==p[j].x_advance && g->advance_y==p[j].y_advance);
        CHECK(g->offset_x==p[j].x_offset && g->offset_y==p[j].y_offset);
    }
}

int main(int argc, char **argv) {
    CHECK(argc==3);
    XF_GlyphRun *r=xf_run_create(),*independent=xf_run_create();
    XF_FontSet *set=xf_fonts_create();
    CHECK(r && independent && set);
    XF_Style en={.direction=HB_DIRECTION_LTR,.language=hb_language_from_string("en",-1),.editable=true};
    CHECK(!xf_run_shape(r,set,"",0,0,0,&en));
    CHECK(!xf_fonts_add_path(set,NULL,20));
    add(set,argv[2],"base.ttf");
    CHECK(xf_run_shape(r,set,"❤️",6,0,6,&en));
    CHECK(xf_run_metrics(r).degraded==1 && xf_run_metrics(r).missing==0);
    CHECK(xf_run_at(r,0)->flags&XF_BASE_ONLY);
    add(set,argv[2],"full.ttf");
    const char *combo="é❤️👩‍💻🇨🇳";
    CHECK(xf_run_shape(r,set,combo,strlen(combo),0,strlen(combo),&en));
    CHECK(xf_run_metrics(r).count==4 && !xf_run_metrics(r).degraded && !xf_run_metrics(r).missing);
    uint32_t expected[]={0,3,9,20,28};
    for (unsigned i=0;i<4;i++) {
        const XF_Position *p=xf_run_at(r,i);
        CHECK(p && p->face==1 && p->id==9+i && p->start==expected[i] && p->end==expected[i+1]);
    }
    for (uint32_t i=0;i<=28;i++) {
        int64_t x;
        CHECK(xf_run_caret(r,i,&x)==(i==0 || i==3 || i==9 || i==20 || i==28));
    }
    CHECK(!xf_run_shape(r,set,combo,strlen(combo),1,2,&en));
    CHECK(!xf_run_at(r,0) && !xf_run_metrics(r).count);
    CHECK(!xf_run_shape(r,set,combo,strlen(combo),3,3,&en));
    CHECK(!xf_run_shape(r,set,"\xc0\x80",2,0,2,&en));
    CHECK(!xf_run_shape(r,set,"a",1,SIZE_MAX,2,&en));
    CHECK(xf_run_shape(r,set,"",0,0,0,&en));
    int64_t x;
    CHECK(!xf_run_metrics(r).count && xf_run_caret(r,0,&x) && x==0);
    xf_fonts_destroy(set);
    set=xf_fonts_create();
    FT_Library lib; FT_Face ft[2]; XF_HB hb[2];
    const char *names[]={"NotoSans-Regular.ttf","NotoNaskhArabic-Regular.ttf"};
    CHECK(!FT_Init_FreeType(&lib));
    for (int i=0;i<2;i++) {
        char path[4096];
        int n=snprintf(path,sizeof path,"%s/%s",argv[1],names[i]);
        CHECK(n>0 && (size_t)n<sizeof path);
        CHECK(!FT_New_Face(lib,path,0,&ft[i]) && !FT_Set_Pixel_Sizes(ft[i],0,36));
        CHECK(xf_hb_init(&hb[i],ft[i]) && xf_fonts_add(set,&hb[i]));
    }
    CHECK(xf_run_shape(r,set,"office",6,0,6,&en));
    CHECK(xf_run_metrics(r).count==4 && xf_run_metrics(r).ascent>0 && xf_run_metrics(r).descent<0);
    CHECK(xf_run_at(r,1)->start==1 && xf_run_at(r,1)->end==4);
    compare_to_hb(r,hb,"office",HB_DIRECTION_LTR,HB_SCRIPT_LATIN,"en",0);
    check_stops(r,"office","1111111",false);
    hb_feature_t liga;
    CHECK(hb_feature_from_string("liga=0",-1,&liga));
    XF_Style off=en;
    off.features=&liga; off.count=1;
    CHECK(xf_run_shape(independent,set,"xxoffice!",9,2,6,&off));
    CHECK(xf_run_metrics(independent).count==6 && xf_run_at(independent,0)->start==2 &&
          xf_run_at(independent,5)->end==8);
    XF_Glyph mask;
    CHECK(xf_run_raster(r,1,&mask) && mask.id==xf_run_at(r,1)->id && mask.width>0 && mask.height>0);
    CHECK(!xf_run_raster(r,4,&mask) && !xf_run_at(r,4));
    CHECK(xf_run_shape(r,set,"a中b",5,0,5,&en));
    CHECK(xf_run_metrics(r).missing==1 && xf_run_metrics(r).count==3);
    CHECK(xf_run_at(r,1)->start==1 && xf_run_at(r,1)->end==4 && (xf_run_at(r,1)->flags&XF_MISSING));
    add(set,argv[1],"NotoSansCJKsc-Regular.otf");
    CHECK(xf_run_shape(r,set,"a中b",5,0,5,&en) && !xf_run_metrics(r).missing);
    CHECK(xf_run_at(r,1)->face==2 && xf_run_at(r,2)->face==0);
    check_stops(r,"a中b","110011",false);
    XF_Style rtl={.direction=HB_DIRECTION_RTL,.language=hb_language_from_string("ar",-1)};
    CHECK(xf_run_shape(r,set,"سلام",8,0,8,&rtl));
    compare_to_hb(r,hb+1,"سلام",HB_DIRECTION_RTL,HB_SCRIPT_ARABIC,"ar",1);
    check_stops(r,"سلام","101010101",true);
    CHECK(xf_run_shape(r,set,"س中م",7,0,7,&rtl) && xf_run_at(r,0)->start==5 && xf_run_at(r,2)->end==2);
    XF_Style vertical={.direction=HB_DIRECTION_TTB,.language=hb_language_from_string("ja",-1)};
    CHECK(xf_run_shape(r,set,"骨、春",9,0,9,&vertical));
    CHECK(xf_run_metrics(r).advance_x==0 && xf_run_metrics(r).advance_y<0);
    check_stops(r,"骨、春","1001001001",false);
    CHECK(xf_run_caret(r,9,&x) && x==-xf_run_metrics(r).advance_y);
    for (unsigned i=0;i<3;i++) CHECK(xf_run_raster(r,i,&mask) && mask.width>0);
    mixed_vertical(set);
    xf_run_trim(r);
    CHECK(!xf_run_at(r,0) && !xf_run_caret(r,0,&x));
    CHECK(xf_run_shape(r,set,"A",1,0,1,&en));
    xf_fonts_destroy(set);
    CHECK(xf_run_at(r,0) && xf_run_caret(r,1,&x) && x>0);
    xf_run_destroy(r); xf_run_destroy(independent);
    for (int i=0;i<2;i++) { xf_hb_close(&hb[i]); FT_Done_Face(ft[i]); }
    FT_Done_FreeType(lib);
    puts("Glyph ranges, ordered fallback, metrics, carets, bidi runs and lazy masks passed");
    return 0;
}
