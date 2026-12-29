/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "browser_internal.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <unicode/utf8.h>

/* A failed change never destroys the previous line. Swap the two buffers
 * only after coverage, positions and caret stops are all ready. */
typedef struct { char *data; size_t capacity; } Storage;
typedef struct XF_Edit {
    Storage text, next;
    size_t bytes, fonts;
    XF_GlyphRun scratch;
    XF_Style style;
    hb_feature_t features[];
} XF_Edit;

static char *fit(Storage *s,size_t n) {
    if (!n) n=1;
    if (n<=s->capacity) return s->data;
    size_t cap=n+n/4;
    char *p=realloc(s->data,cap);
    if (!p) return NULL;
    s->data=p;
    s->capacity=cap;
    return p;
}

bool xf_browser_record(XF_GlyphRun *r,const char *line,size_t n,const XF_Style *s) {
    size_t extra=(size_t)s->count*sizeof(hb_feature_t);
    if (extra/sizeof(hb_feature_t)!=s->count || extra>SIZE_MAX-sizeof(XF_Edit)) return false;
    XF_Edit *e=calloc(1,sizeof *e+extra);
    if (!e) return false;
    if (!fit(&e->text,n)) { free(e); return false; }
    memcpy(e->text.data,line,n);
    e->bytes=n;
    e->fonts=r->fonts->count;
    e->style=*s;
    if (extra) memcpy(e->features,s->features,extra);
    e->style.features=extra?e->features:NULL;
    r->edit=e;
    return true;
}

void xf_browser_forget(XF_GlyphRun *r) {
    XF_Edit *e=r->edit;
    if (!e) return;
    xf_run_trim(&e->scratch);
    free(e->text.data);
    free(e->next.data);
    free(e);
    r->edit=NULL;
}

/* Logical order on both sides lets a single splice cover RTL, LTR and
 * vertical runs. Glyph arrays returned to the host stay in visual order. */
typedef struct { const XF_Position *pos; size_t n; bool reverse; } Order;
static const XF_Position *at(Order a,size_t i) { return a.pos+(a.reverse?a.n-1-i:i); }
static size_t lower(Order a,uint32_t byte) {
    size_t lo=0,hi=a.n;
    while (lo<hi) {
        size_t i=lo+(hi-lo)/2;
        if (at(a,i)->start<byte) lo=i+1;
        else hi=i;
    }
    return lo;
}
/* Copy an entire unchanged script/font span only when both ends and all
 * context supplied to HarfBuzz still match. Font additions disable reuse. */
bool xf_browser_reuse(XF_GlyphRun *r,int32_t len,size_t a,size_t z,
                      const XF_Style *s,XF_Change *edit) {
    const XF_GlyphRun *old=edit->old;
    if (!old) return false;
    size_t start=r->cells[a].byte,end=r->cells[z].byte;
    size_t i,j;
    int delta=0;
    if (z<=edit->left_cells && end+XF_CONTEXT_BYTES<=edit->prefix) {
        i=a; j=z;
    } else if (a>=edit->right_cells && (size_t)len-start+XF_CONTEXT_BYTES<=edit->suffix) {
        i=old->cells_used-(r->cells_used-a);
        j=old->cells_used-(r->cells_used-z);
        delta=len-(int)old->edit->bytes;
    } else return false;
    XF_Cluster c=old->cells[i];
    if ((i && old->cells[i-1].script==c.script && old->cells[i-1].face==c.face) ||
        (j<old->cells_used && old->cells[j].script==c.script && old->cells[j].face==c.face))
        return false;
    Order order={old->positions,old->metrics.count,HB_DIRECTION_IS_BACKWARD(s->direction)};
    size_t lo=lower(order,old->cells[i].byte),hi=lower(order,old->cells[j].byte);
    size_t count=hi-lo,used=r->metrics.count;
    if (!count || count>INT_MAX-used || !xf_browser_reserve(r,used+count)) return false;
    XF_Position *dst=r->positions+used;
    memcpy(dst,order.pos+(order.reverse?order.n-hi:lo),count*sizeof *dst);
    if (delta) for (size_t k=0;k<count;k++) {
        dst[k].start=(uint32_t)((int64_t)dst[k].start+delta);
        dst[k].end=(uint32_t)((int64_t)dst[k].end+delta);
    }
    edit->stats.reused_glyphs+=count;
    r->metrics.count+=count;
    return true;
}
static bool safe(Order a,size_t i) {
    uint32_t byte=at(a,i)->start;
    if (i && at(a,i-1)->start==byte) return false;
    for (;i<a.n && at(a,i)->start==byte;i++)
        if (at(a,i)->flags&(XF_UNSAFE_BREAK|XF_UNSAFE_CONCAT)) return false;
    return true;
}
static bool uniform(const XF_GlyphRun *r,XF_Cluster first) {
    if (!r->cells_used) return false;
    for (size_t i=0;i<r->cells_used;i++) {
        XF_Cluster c=r->cells[i];
        if (c.face!=first.face || c.script!=first.script || (c.flags&XF_BASE_ONLY)) return false;
    }
    return true;
}
static size_t boundary(const XF_GlyphRun *r,uint32_t byte) {
    size_t lo=0,hi=r->cells_used;
    while (lo<hi) {
        size_t mid=lo+(hi-lo)/2;
        if (r->cells[mid].byte<byte) lo=mid+1; else hi=mid;
    }
    return r->cells[lo].byte==byte?lo:SIZE_MAX;
}
static uint32_t shifted(uint32_t byte,int delta) {
    return (uint32_t)((int64_t)byte+delta);
}
static bool identical(const XF_Position *p,const XF_Position *q,int delta) {
    return shifted(p->start,delta)==q->start && shifted(p->end,delta)==q->end &&
        p->id==q->id && p->face==q->face && p->flags==q->flags &&
        p->advance_x==q->advance_x && p->advance_y==q->advance_y &&
        p->offset_x==q->offset_x && p->offset_y==q->offset_y;
}
static bool check_edge(Order a,size_t i,Order b,size_t j,int delta) {
    /* Require a matching glyph on both sides as well as HarfBuzz's
     * independent safe-to-concat decisions for the two versions. */
    return j && j<b.n && safe(b,j) && identical(at(a,i-1),at(b,j-1),delta) &&
           identical(at(a,i),at(b,j),delta);
}

typedef enum { RETRY, FAILED, DONE } Attempt;
static Attempt splice(const XF_GlyphRun *old,XF_GlyphRun *r,const char *line,int len,
                      uint32_t start,uint32_t end,XF_EditStats *stats) {
    XF_Edit *e=old->edit;
    bool reverse=HB_DIRECTION_IS_BACKWARD(e->style.direction);
    Order a={old->positions,old->metrics.count,reverse};
    if (a.n<16 || old->metrics.missing || old->metrics.degraded ||
        !uniform(old,old->cells[0]) || !uniform(r,old->cells[0])) return RETRY;
    int delta=len-(int)e->bytes;
    size_t left=0,right=a.n;
    unsigned count=0;
    for (size_t i=lower(a,start);i>0;) {
        --i;
        if (safe(a,i) && ++count==2) { left=i; break; }
    }
    count=0;
    for (size_t i=lower(a,end);i<a.n;i++) {
        if (safe(a,i) && ++count==3) { right=i; break; }
    }
    if (left<4) left=0;
    if (a.n-right<4) right=a.n;
    if (!left && right==a.n) return RETRY;
    /* The extra context lets us inspect both ends. HarfBuzz has no flag
     * at the end-of-buffer sentinel, so neither join relies on that. */
    uint32_t begin=left?at(a,left-3)->start:0;
    uint32_t finish=right<a.n?shifted(at(a,right+3)->end,delta):(uint32_t)len;
    if (finish<=begin || finish-begin>=(uint32_t)len) return RETRY;
    size_t u=boundary(r,begin),v=boundary(r,finish);
    if (u==SIZE_MAX || v==SIZE_MAX) return RETRY;
    stats->shaped_bytes+=finish-begin;
    if (!xf_browser_span(r,line,len,u,v,&e->style)) return FAILED;
    Order b={r->positions,r->metrics.count,reverse};
    size_t l=left?lower(b,at(a,left)->start):0;
    size_t h=right<a.n?lower(b,shifted(at(a,right)->start,delta)):b.n;
    if (l>=h || (left && !check_edge(a,left,b,l,0)) ||
        (right<a.n && !check_edge(a,right,b,h,delta))) return RETRY;

    size_t tail=a.n-right, changed=h-l;
    size_t total=left+changed+tail;
    if (total>INT_MAX || !xf_browser_reserve(r,total)) return FAILED;
    XF_Position *dst=r->positions;
    memmove(dst+(reverse?tail:left),dst+(reverse?b.n-h:l),changed*sizeof *dst);
    memcpy(dst+(reverse?tail+changed:0),a.pos+(reverse?a.n-left:0),left*sizeof *dst);
    XF_Position *suffix=dst+(reverse?0:left+changed);
    memcpy(suffix,a.pos+(reverse?0:right),tail*sizeof *dst);
    if (delta) for (size_t i=0;i<tail;i++) {
        suffix[i].start=shifted(suffix[i].start,delta);
        suffix[i].end=shifted(suffix[i].end,delta);
    }
    r->metrics.count=total;
    stats->reused_glyphs=left+tail;
    return xf_browser_place(r,line,len,0,r->cells_used,&e->style,0)?DONE:FAILED;
}

bool xf_run_edit(XF_GlyphRun *r,size_t start,size_t remove,const char *insert,size_t bytes,
                 XF_EditStats *result) {
    XF_EditStats stats={0};
    if (result) *result=stats;
    if (!r || !r->ready || !r->edit || (bytes && !insert)) return false;
    XF_Edit *e=r->edit;
    const char *src=e->text.data;
    if (start>e->bytes || remove>e->bytes-start || bytes>INT_MAX-(e->bytes-remove)) return false;
    size_t end=start+remove,tail=e->bytes-end,len=start+bytes+tail;
    if ((start<e->bytes && U8_IS_TRAIL(src[start])) || (tail && U8_IS_TRAIL(src[end]))) return false;
    for (int32_t i=0;i<(int32_t)bytes;) {
        UChar32 cp;
        U8_NEXT(insert,i,(int32_t)bytes,cp);
        if (cp<0) return false;
    }
    bool unchanged=e->fonts==r->fonts->count;
    for (size_t i=0;i<r->fonts->count;i++) if (!xf_instance_begin(&r->fonts->faces[i])) return false;
    if (unchanged && remove==bytes && (!bytes || !memcmp(src+start,insert,bytes))) {
        if (result) result->reused_glyphs=r->metrics.count;
        return true;
    }
    char *line=fit(&e->next,len);
    if (!line) return false;
    memcpy(line,src,start);
    if (bytes) memcpy(line+start,insert,bytes);
    memcpy(line+start+bytes,src+end,tail);
    XF_GlyphRun *work=&e->scratch;
    XF_Change edit={.old=unchanged?r:NULL,.prefix=start,.suffix=tail};
    if (!xf_browser_prepare(work,r->fonts,line,(int)len,0,(int)len,&e->style,&edit)) return false;
    Attempt attempt=unchanged?splice(r,work,line,(int)len,(uint32_t)start,(uint32_t)end,&edit.stats):RETRY;
    if (attempt==FAILED) return false;
    if (attempt==RETRY) {
        if (!xf_browser_segments(work,line,(int)len,&e->style,&edit)) return false;
    }
    Storage temp=e->text;
    e->text=e->next; e->next=temp; e->bytes=len; e->fonts=r->fonts->count;
    XF_GlyphRun prior=*r;
    *r=*work; r->edit=e; r->ready=true;
    *work=prior; work->edit=NULL;
    if (result) *result=edit.stats;
    return true;
}
