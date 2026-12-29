/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#ifndef ASTER_XFONT_CSS_H
#define ASTER_XFONT_CSS_H
#include "properties.h"
#include "aster/xfont_options.h"
#include <math.h>
typedef struct {
    CssProperty prop;
    unsigned bit;
    const char *names[7];
} XFontKeyword;

static inline bool xfont_variant(const CssSyntax *s,CssRange r,CssProperty p,uint32_t *flags)
{
    static const XFontKeyword groups[]={
        {CSS_FONT_VARIANT_LIGATURES,ASTER_OT_COMMON,{"common-ligatures","no-common-ligatures"}},
        {CSS_FONT_VARIANT_LIGATURES,ASTER_OT_DISC,{"discretionary-ligatures","no-discretionary-ligatures"}},
        {CSS_FONT_VARIANT_LIGATURES,ASTER_OT_HIST,{"historical-ligatures","no-historical-ligatures"}},
        {CSS_FONT_VARIANT_LIGATURES,ASTER_OT_CONTEXT,{"contextual","no-contextual"}},
        {CSS_FONT_VARIANT_CAPS,ASTER_OT_CAPS,{"small-caps","all-small-caps","petite-caps","all-petite-caps","unicase","titling-caps"}},
        {CSS_FONT_VARIANT_NUMERIC,ASTER_OT_FIGURE,{"lining-nums","oldstyle-nums"}},
        {CSS_FONT_VARIANT_NUMERIC,ASTER_OT_SPACING,{"proportional-nums","tabular-nums"}},
        {CSS_FONT_VARIANT_NUMERIC,ASTER_OT_FRACTION,{"diagonal-fractions","stacked-fractions"}},
        {CSS_FONT_VARIANT_NUMERIC,ASTER_OT_ORDINAL,{"ordinal"}},
        {CSS_FONT_VARIANT_NUMERIC,ASTER_OT_ZERO,{"slashed-zero"}},
        {CSS_FONT_VARIANT_EAST_ASIAN,ASTER_OT_EAST,{"jis78","jis83","jis90","jis04","simplified","traditional"}},
        {CSS_FONT_VARIANT_EAST_ASIAN,ASTER_OT_WIDTH,{"full-width","proportional-width"}},
        {CSS_FONT_VARIANT_EAST_ASIAN,ASTER_OT_RUBY,{"ruby"}},
        {CSS_FONT_VARIANT_POSITION,ASTER_OT_POSITION,{"sub","super"}}
    };
    uint32_t bits=0,seen=0;
    for(uint32_t i=css_space(s,r.begin,r.end);i<r.end;i=css_space(s,i+1,r.end)){
        const CssToken *t=&s->tokens[i];
        if(t->kind!=CSS_IDENT)return false;
        if(!bits && p==CSS_FONT_VARIANT_LIGATURES && css_equal(s,t->text,"none",true) &&
           css_space(s,i+1,r.end)==r.end){bits=0xaa;break;}
        bool found=false;
        for(unsigned k=0;k<sizeof(groups)/sizeof(*groups) && !found;++k){
            const XFontKeyword *g=&groups[k];
            if(g->prop!=p || (seen&(1u<<k)))continue;
            for(unsigned j=0;g->names[j];++j)if(css_equal(s,t->text,g->names[j],true)){
                bits|=(j+1u)<<g->bit;seen|=1u<<k;found=true;break;
            }
        }
        if(!found)return false;
    }
    if(flags)*flags=bits;
    return bits!=0;
}

static inline bool xfont_list(const CssSyntax *s,CssRange r,bool axes,
                              AsterOTSetting *items,unsigned *used)
{
    unsigned n=0;
    for(uint32_t i=css_space(s,r.begin,r.end);i<r.end;){
        const CssToken *t=&s->tokens[i];
        if(t->kind!=CSS_STRING || n>=ASTER_OT_LIMIT)return false;
        AsterStringView tag=css_text(s,t->text);
        if(tag.length!=4)return false;
        AsterOTSetting opt={.tag=0,.value=1};
        for(unsigned j=0;j<4;++j){
            unsigned char ch=(unsigned char)tag.data[j];
            if(ch<0x20 || ch>0x7e)return false;
            opt.tag=(opt.tag<<8)|ch;
        }
        i=css_space(s,i+1,r.end);
        if(i<r.end && s->tokens[i].kind!=CSS_COMMA){
            t=&s->tokens[i];
            if(axes){
                if(t->kind!=CSS_NUMBER || !isfinite(t->number) || fabs(t->number)>3.4028234e38)return false;
                opt.coordinate=(float)t->number;
            }else if(t->kind==CSS_IDENT && css_equal(s,t->text,"off",true))opt.value=0;
            else if(t->kind==CSS_IDENT && css_equal(s,t->text,"on",true))opt.value=1;
            else if(t->kind==CSS_NUMBER && (t->flags&CSS_INTEGER) && t->number>=0 && t->number<=UINT32_MAX)
                opt.value=(uint32_t)t->number;
            else return false;
            i=css_space(s,i+1,r.end);
        }else if(axes)return false;
        if(items)items[n]=opt;
        ++n;
        if(i==r.end)break;
        if(s->tokens[i].kind!=CSS_COMMA)return false;
        i=css_space(s,i+1,r.end);
        if(i==r.end)return false;
    }
    if(used)*used=n;
    return n!=0;
}
static inline size_t xfont_aligned(size_t n)
{ return (n+3u)&~(size_t)3u; }
#endif
