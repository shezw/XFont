/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#ifndef ASTER_XFONT_SHAPE_H
#define ASTER_XFONT_SHAPE_H
#include "aster/xfont_options.h"
#include "xfont_hb.h"

/* CSS high-level switches are applied first. An explicit tag wins, including
 * repeated user entries. All ranges apply to this run's original line. */
static inline unsigned xfont_features(const AsterOTOptions *o,hb_feature_t *dst)
{
    unsigned n=0;
    unsigned bits=o->variants;
#define GET(bit,mask) ((bits >> ASTER_OT_##bit)&(mask))
#define SET(name,v) do { dst[n++]=(hb_feature_t){hb_tag_from_string((name),4),(v),0,HB_FEATURE_GLOBAL_END}; } while(0)
#define SWITCH(name,bit) do { if(GET(bit,3))SET(name,GET(bit,3)==1); } while(0)
    if(o->kerning)SET("kern",o->kerning==1);
    SWITCH("liga",COMMON); SWITCH("clig",COMMON); SWITCH("dlig",DISC);
    SWITCH("hlig",HIST); SWITCH("calt",CONTEXT);
    static const char *const caps[]={"","smcp","smcp","pcap","pcap","unic","titl"};
    static const char *const east[]={"","jp78","jp83","jp90","jp04","smpl","trad"};
    unsigned cap=GET(CAPS,7),variant=GET(EAST,7);
    if(cap && cap<=6)SET(caps[cap],1);
    if(cap==2 || cap==4)SET(cap==2?"c2sc":"c2pc",1);
    if(variant && variant<=6)SET(east[variant],1);
    if(GET(WIDTH,3))SET(GET(WIDTH,3)==1?"fwid":"pwid",1);
    if(GET(RUBY,1))SET("ruby",1);
    if(GET(FIGURE,3))SET(GET(FIGURE,3)==1?"lnum":"onum",1);
    if(GET(SPACING,3))SET(GET(SPACING,3)==1?"pnum":"tnum",1);
    if(GET(FRACTION,3))SET(GET(FRACTION,3)==1?"frac":"afrc",1);
    if(GET(ORDINAL,1))SET("ordn",1);
    if(GET(ZERO,1))SET("zero",1);
    if(GET(POSITION,3))SET(GET(POSITION,3)==1?"subs":"sups",1);
#undef GET
#undef SET
#undef SWITCH
    for(unsigned k=0;k<o->count;++k){
        const AsterOTSetting *f=&o->features[k];
        unsigned j=0;while(j<n && dst[j].tag!=f->tag)++j;
        if(j==n)++n;
        dst[j]=(hb_feature_t){f->tag,f->value,0,HB_FEATURE_GLOBAL_END};
    }
    return n;
}

static inline bool xfont_run(hb_font_t *font,hb_buffer_t *b,const uint32_t *line,
        size_t len,size_t start,size_t end,hb_direction_t dir,hb_script_t script,
        hb_language_t language,const AsterOTOptions *o)
{
    hb_feature_t features[ASTER_OT_LIMIT+18];
    unsigned n=xfont_features(o,features);
    return xf_hb_run32_ex(font,b,line,len,start,end,dir,script,language,features,n,HB_BUFFER_FLAG_DEFAULT);
}
#endif
