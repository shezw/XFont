/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "xfont_browser.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static unsigned iteration;
#define CHECK(x) do {if(!(x)){fprintf(stderr,"edit %u, line %d: %s\n",iteration,__LINE__,#x);exit(1);}}while(0)
static uint32_t tick=3781;
static uint32_t next(void) { tick=tick*1664525u+1013904223u;return tick; }
static bool same(const XF_Position *a,const XF_Position *b) {
    return a->id==b->id && a->face==b->face && a->start==b->start && a->end==b->end &&
        a->advance_x==b->advance_x && a->advance_y==b->advance_y && a->flags==b->flags &&
        a->offset_x==b->offset_x && a->offset_y==b->offset_y;
}
static void compare(XF_GlyphRun *actual,XF_GlyphRun *ref,size_t bytes) {
    XF_Metrics a=xf_run_metrics(actual),b=xf_run_metrics(ref);
    CHECK(a.count==b.count && a.missing==b.missing && a.degraded==b.degraded);
    CHECK(a.ascent==b.ascent && a.descent==b.descent && a.line_height==b.line_height);
    CHECK(a.advance_x==b.advance_x && a.advance_y==b.advance_y);
    for(size_t i=0;i<a.count;i++) {
        const XF_Position *p=xf_run_at(actual,i), *q=xf_run_at(ref,i);
        if(!same(p,q))fprintf(stderr,"glyph %zu id %u/%u bytes %u/%u flags %u/%u\n",
                             i,p->id,q->id,p->start,q->start,p->flags,q->flags);
        CHECK(same(p,q));
    }
    for(size_t i=0;i<=bytes;i++) {
        int64_t x=0,y=0;
        CHECK(xf_run_caret(actual,i,&x)==xf_run_caret(ref,i,&y) && x==y);
    }
    for(int i=0;i<6;i++) {
        int64_t pos=(a.advance_x-a.advance_y)*i/5;
        uint32_t x,y;
        CHECK(xf_run_hit(actual,pos,&x) && xf_run_hit(ref,pos,&y) && x==y);
    }
}
static void add(XF_FontSet *set,const char *dir,const char *file) {
    char path[4096];
    int n=snprintf(path,sizeof path,"%s/%s",dir,file);
    CHECK(n>0 && (size_t)n<sizeof path && xf_fonts_add_path(set,path,32));
}
static void invalidate(const char *dir) {
    XF_FontSet *set=xf_fonts_create();
    XF_GlyphRun *r=xf_run_create();
    XF_Style style={.direction=HB_DIRECTION_LTR};
    CHECK(set && r);
    add(set,dir,"NotoSans-Regular.ttf");
    CHECK(xf_run_shape(r,set,"xyz",3,0,3,&style) && !xf_run_edit(r,1,1,NULL,0,NULL));
    style.editable=true;
    CHECK(xf_run_shape(r,set,"xyz",3,1,2,&style) && !xf_run_edit(r,1,1,NULL,0,NULL));
    CHECK(xf_run_shape(r,set,"春",3,0,3,&style) && xf_run_metrics(r).missing==1);
    XF_EditStats stats;
    add(set,dir,"NotoSansCJKsc-Regular.otf");
    CHECK(xf_run_edit(r,0,0,NULL,0,&stats));
    CHECK(stats.shaped_bytes==3 && !stats.reused_glyphs && !xf_run_metrics(r).missing);
    CHECK(xf_run_at(r,0)->face==1 && xf_run_edit(r,0,3,"春",3,&stats));
    CHECK(stats.reused_glyphs==1 && !stats.shaped_bytes);
    CHECK(!xf_run_edit(r,0,0,"a",SIZE_MAX,NULL));
    CHECK(!xf_run_edit(r,0,0,NULL,1,NULL));
    xf_run_destroy(r);
    xf_fonts_destroy(set);
}
static size_t boundary(const char *s,size_t n,size_t i) {
    while (i<n && (s[i]&0xc0)==0x80) ++i;
    return i;
}
static void edits(XF_FontSet *set,const char *lang,hb_direction_t dir,const char *sample,
                  const char *choices[],size_t rounds,bool require_reuse,unsigned orientation) {
    XF_GlyphRun *run=xf_run_create(), *ref=xf_run_create();
    CHECK(run && ref);
    hb_feature_t feature;
    CHECK(hb_feature_from_string("kern=1",-1,&feature));
    XF_Style style={.direction=dir,.editable=true,.language=hb_language_from_string(lang,-1),
                    .orientation=orientation,
                    .features=&feature,.count=1};
    char src[8192]={0};
    for(int i=0;i<12;i++) strcat(src,sample);
    size_t n=strlen(src);
    CHECK(xf_run_shape(run,set,src,n,0,n,&style));
    hb_feature_t backup=feature;
    feature.value=0;
    style.features=&backup;
    size_t reused=0,submitted=0,full=0,all=0,partial=0,options=0;
    clock_t edit_cost=0,ref_cost=0;
    while(choices[options])++options;
    for(size_t i=0;i<rounds;i++) {
        ++iteration;
        size_t left=boundary(src,n,next()%(n+1));
        size_t end=left;
        int remove=(int)(next()%3);
        while(remove-- && end<n) end=boundary(src,n,end+1);
        const char *ins=choices[next()%options];
        size_t count=strlen(ins);
        CHECK(n+count<sizeof src);
        memmove(src+left+count,src+end,n-end);
        memcpy(src+left,ins,count);
        size_t old=n;
        n=n-(end-left)+count;
        src[n]=0;
        XF_EditStats stats;
        clock_t t=clock();
        CHECK(xf_run_edit(run,left,end-left,ins,count,&stats));
        edit_cost+=clock()-t;
        t=clock();
        CHECK(xf_run_shape(ref,set,src,n,0,n,&style));
        ref_cost+=clock()-t;
        submitted+=stats.shaped_bytes; full+=n; reused+=stats.reused_glyphs;
        all+=xf_run_metrics(run).count;
        if (stats.reused_glyphs && stats.shaped_bytes && stats.shaped_bytes<n) ++partial;
        if(xf_run_metrics(run).advance_x!=xf_run_metrics(ref).advance_x ||
           xf_run_metrics(run).count!=xf_run_metrics(ref).count)
            fprintf(stderr,"%s %zu->%zu replace [%zu,%zu), insert %s. reused=%zu\n%s\n",
                    lang,old,n,left,end,ins,stats.reused_glyphs,src);
        compare(run,ref,n);
        CHECK(!xf_run_edit(run,n+1,0,"",0,NULL) && !xf_run_edit(run,0,0,"\xc0",1,NULL));
        CHECK(xf_run_metrics(run).count==xf_run_metrics(ref).count);
    }
    printf("%s %s %zu edits, %zu partial, shaped %zu/%zu bytes, reused %zu/%zu glyphs, CPU %.1f/%.1f ms\n",
           lang,hb_direction_to_string(dir),rounds,partial,submitted,full,reused,all,
           1000.*edit_cost/CLOCKS_PER_SEC,1000.*ref_cost/CLOCKS_PER_SEC);
    if(require_reuse) CHECK(partial>rounds/3 && submitted<full);
    CHECK(xf_run_edit(run,0,n,NULL,0,NULL) && !xf_run_metrics(run).count);
    CHECK(xf_run_edit(run,0,0,"中文",6,NULL));
    CHECK(!xf_run_edit(run,1,1,NULL,0,NULL));
    CHECK(xf_run_edit(run,0,3,"a",1,NULL));
    CHECK(xf_run_shape(ref,set,"a文",4,0,4,&style));
    compare(run,ref,4);
    xf_run_trim(run);
    CHECK(!xf_run_edit(run,0,0,NULL,0,NULL));
    xf_run_destroy(run);
    xf_run_destroy(ref);
}
int main(int argc,char **argv) {
    CHECK(argc>=3 && argc<=5);
    unsigned rounds=argc>=4?(unsigned)strtoul(argv[3],NULL,10):350;
    if (argc==5) tick=(uint32_t)strtoul(argv[4],NULL,10);
    invalidate(argv[1]);
    XF_FontSet *set=xf_fonts_create();
    CHECK(set);
    add(set,argv[1],"NotoSans-Regular.ttf");
    add(set,argv[1],"NotoSansCJKsc-Regular.otf");
    add(set,argv[1],"NotoNaskhArabic-Regular.ttf");
    add(set,argv[1],"NotoSansDevanagari-Regular.ttf");
    add(set,argv[2],"full.ttf");
    const char *latin[]={"f","fi","AV"," ","i","e","t","fl","",NULL};
    const char *han[]={"国","茶","一杯","名","菜单","","市","日",NULL};
    const char *ar[]={"ل","ا","لا","م","ب","س","ُ","","ت",NULL};
    const char *hi[]={"क","न","्","ि","क्ष","ा","त","","म",NULL};
    const char *mix[]={"A","字","🇨🇳","👩‍💻","❤","️","é","क्ष","لا","",NULL};
    edits(set,"en",HB_DIRECTION_LTR,"AV office efficient Ta ffi ",latin,rounds,true,XF_ORIENT_UPRIGHT);
    edits(set,"zh",HB_DIRECTION_LTR,"深圳市南山区中文菜单一杯咖啡",han,rounds,true,XF_ORIENT_UPRIGHT);
    edits(set,"ja",HB_DIRECTION_TTB,"骨直返令春東京中文直書日本語",han,rounds,true,XF_ORIENT_UPRIGHT);
    edits(set,"ar",HB_DIRECTION_RTL,"سلامعليكمالكلامالعربي",ar,rounds,false,XF_ORIENT_UPRIGHT);
    edits(set,"hi",HB_DIRECTION_LTR,"प्रकाशनमस्तेभारतकमलमित्र",hi,rounds,false,XF_ORIENT_UPRIGHT);
    edits(set,"und",HB_DIRECTION_LTR,"office中文👩‍💻",mix,rounds,true,XF_ORIENT_UPRIGHT);
    edits(set,"ar",HB_DIRECTION_RTL,"اللغة العربية من اليمين إلى اليسار ",ar,rounds,true,XF_ORIENT_UPRIGHT);
    edits(set,"hi",HB_DIRECTION_LTR,"प्रकाश नमस्ते भारत कमल मित्र ",hi,rounds,true,XF_ORIENT_UPRIGHT);
    edits(set,"zh",HB_DIRECTION_BTT,"中文竖排自下而上从左向右十二",han,rounds,true,XF_ORIENT_UPRIGHT);
    edits(set,"und",HB_DIRECTION_TTB,"中文office、咖啡€42",mix,rounds,true,XF_ORIENT_MIXED);
    edits(set,"und",HB_DIRECTION_BTT,"سلام你好小杯",mix,rounds,true,XF_ORIENT_MIXED);
    edits(set,"en",HB_DIRECTION_TTB,"office AVATAR efficient Ta ",latin,rounds,true,XF_ORIENT_SIDEWAYS);
    xf_fonts_destroy(set);
    puts("All edits matched full shaping, including positions, cluster flags, carets and hit tests");
    return 0;
}
