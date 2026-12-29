/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#ifndef ASTER_XFONT_MATCH_H
#define ASTER_XFONT_MATCH_H
#include "xfont_shape.h"

/* The same coverage test is used to demand web fonts and to choose a face
 * during layout. Probe only multi-codepoint clusters. Never split one. */
static inline AsterStatus text_match_cluster(AsterText *t,uint32_t id,int size,
        const uint32_t *cp,size_t n,const hb_segment_properties_t *props,
        const AsterOTOptions *ot,XF_Match *match)
{
    AsterStatus s=text_design_style(t,aster_font(t,id),ot,size);
    if(s!=ASTER_OK)return s;
    s=aster_font_size(t,id,size);
    if(s!=ASTER_OK)return s;
    if(!t->hb_buffer)t->hb_buffer=hb_buffer_create();
    if(!t->hb_buffer || t->hb_buffer==hb_buffer_get_empty() || t->scope.failed) {
        hb_buffer_destroy(t->hb_buffer);t->hb_buffer=NULL;return ASTER_NOMEM;
    }
    hb_feature_t features[ASTER_OT_LIMIT+18];
    unsigned count=ot?xfont_features(ot,features):0;
    *match=xf_hb_match32(aster_font(t,id)->hb,t->hb_buffer,cp,n,props,features,count);
    if(*match==XF_MATCH_ERROR || t->scope.failed){
        hb_buffer_destroy(t->hb_buffer);t->hb_buffer=NULL;
        return aster_text_error(t,ASTER_NOMEM);
    }
    return aster_text_error(t,ASTER_OK);
}
#endif
