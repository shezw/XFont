/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "text_internal.h"
#include "xfont_axes.h"
#include <string.h>

typedef struct XFontDesign {
    XF_Axes axes;
    FT_Fixed current[XF_MAX_AXES];
    bool valid, weight;
} XFontDesign;

typedef struct Snapshot {
    struct Snapshot *next;
    uint32_t font, span;
    unsigned count;
    FT_Fixed coords[];
} Snapshot;

enum { BUCKETS=16 };
typedef struct XFontSnapshots {
    size_t refs, charge;
    Snapshot *slots[BUCKETS];
} XFontSnapshots;

static size_t bucket(uint32_t id,uint32_t span) { return (id*13u+span)%BUCKETS; }

AsterStatus text_design_open(AsterText *t,AsterFont *f) {
    XFontDesign *d=aster_allocate(t->owner,sizeof(*d));
    if(!d)return ASTER_NOMEM;
    *d=(XFontDesign){0};
    f->design=d;
    if(xf_ft_axes(f->face,&d->axes))return aster_text_error(t,ASTER_UNSUPPORTED);
    xf_design_default(&d->axes,d->current);
    for(unsigned i=0;i<d->axes.count;i++)
        if(d->axes.axis[i].tag==HB_TAG('w','g','h','t'))d->weight=true;
    d->valid=true;
    return ASTER_OK;
}

bool text_has_weight(const AsterFont *f) { return f->design && f->design->weight; }

AsterStatus text_design_restore(AsterText *t,AsterFont *f,const FT_Fixed *coords) {
    XFontDesign *d=f->design;
    if(!d)return ASTER_OK;
    if(!coords)return ASTER_INVALID;
    size_t n=d->axes.count*sizeof(FT_Fixed);
    if(d->valid && !memcmp(d->current,coords,n))return ASTER_OK;
    d->valid=false;
    f->size=-1;
    memcpy(d->current,coords,n);
    if(xf_ft_design(f->face,&d->axes,d->current))return aster_text_error(t,ASTER_CORRUPT);
    d->valid=true;
    return aster_text_error(t,ASTER_OK);
}

AsterStatus text_design_style(AsterText *t,AsterFont *f,const AsterOTOptions *o,int size) {
    if(!f || !f->design)return ASTER_OK;
    const XF_Axes *axes=&f->design->axes;
    FT_Fixed coords[XF_MAX_AXES];
    xf_design_default(axes,coords);
    if(o){
        if(o->weight)xf_design_set(axes,coords,HB_TAG('w','g','h','t'),o->weight);
        if(o->width || o->weight)xf_design_set(axes,coords,HB_TAG('w','d','t','h'),o->width);
        if(o->italic){
            if(!xf_design_set(axes,coords,HB_TAG('i','t','a','l'),1))
                xf_design_set(axes,coords,HB_TAG('s','l','n','t'),-14);
        }else if(o->slant){
            if(!xf_design_set(axes,coords,HB_TAG('s','l','n','t'),o->slant))
                xf_design_set(axes,coords,HB_TAG('i','t','a','l'),1);
        }
        if(!o->optical)xf_design_set(axes,coords,HB_TAG('o','p','s','z'),size/64.f);
        for(unsigned i=0;i<o->axis_count;i++)
            xf_design_set(axes,coords,o->axes[i].tag,o->axes[i].coordinate);
    }
    return text_design_restore(t,f,coords);
}

static Snapshot *find(const XFontSnapshots *map,uint32_t id,uint32_t span) {
    if(map)for(Snapshot *s=map->slots[bucket(id,span)];s;s=s->next)
        if(s->font==id && s->span==span)return s;
    return NULL;
}

/* One normalized vector per (font, style span), only on variable-font ink.
 * Never keep pointers to a computed style in a layout or raster cache. */
AsterStatus text_design_capture(AsterTextLayout *l,AsterFont *f,uint32_t span) {
    XFontDesign *d=f->design;
    if(!d)return ASTER_OK;
    XFontSnapshots *map=l->snapshots;
    if(!map){
        map=aster_allocate(l->text->owner,sizeof(*map));
        if(!map)return ASTER_NOMEM;
        *map=(XFontSnapshots){.refs=1,.charge=sizeof(*map)+sizeof(AsterAllocation)};
        l->snapshots=map;
    }
    size_t n=d->axes.count*sizeof(FT_Fixed);
    Snapshot *s=find(map,f->id,span);
    if(s)return memcmp(s->coords,d->current,n)?ASTER_INVALID:ASTER_OK;
    size_t i=bucket(f->id,span);
    s=aster_allocate(l->text->owner,sizeof(*s)+n);
    if(!s)return ASTER_NOMEM;
    *s=(Snapshot){.next=map->slots[i],.font=f->id,.span=span,.count=d->axes.count};
    memcpy(s->coords,d->current,n);
    map->charge+=sizeof(*s)+n+sizeof(AsterAllocation);
    map->slots[i]=s;
    return ASTER_OK;
}

const FT_Fixed *text_design_lookup(const AsterTextLayout *l,const AsterGlyph *g,size_t *bytes) {
    const Snapshot *s=find(l->snapshots,g->font,g->span);
    *bytes=s?s->count*sizeof(FT_Fixed):0;
    return s?s->coords:NULL;
}
void text_design_share(AsterTextLayout *l,const AsterTextLayout *source) {
    l->snapshots=source->snapshots;
    if(l->snapshots)++l->snapshots->refs;
}
size_t text_design_bytes(const AsterTextLayout *l) { return l->snapshots?l->snapshots->charge:0; }
void text_design_release(AsterTextLayout *l) {
    XFontSnapshots *map=l->snapshots;
    if(!map || --map->refs)return;
    for(size_t i=0;i<BUCKETS;i++)while(map->slots[i]){
        Snapshot *s=map->slots[i];
        map->slots[i]=s->next;
        aster_free(l->text->owner,s);
    }
    aster_free(l->text->owner,map);
}
