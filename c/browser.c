/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "browser_internal.h"
#include "xfont_color.h"
#include <hb-ot.h>
#include FT_BITMAP_H
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <unicode/ubrk.h>
#include <unicode/uchar.h>
#include <unicode/utf8.h>
#include <unicode/utext.h>

static void *reserve(void *data, size_t *capacity, size_t wanted, size_t unit) {
    if (wanted<=*capacity) return data;
    size_t limit=SIZE_MAX/unit;
    if (wanted>limit) return NULL;
    size_t n=*capacity ? *capacity : 4;
    while (n<wanted && n<=limit/2) n*=2;
    if (n<wanted) n=wanted;
    void *p=realloc(data,n*unit);
    if (p) *capacity=n;
    return p;
}

XF_FontSet *xf_fonts_create(void) { return calloc(1,sizeof(XF_FontSet)); }
void xf_fonts_destroy(XF_FontSet *set) {
    if (!set) return;
    for (size_t i=0;i<set->count;i++) xf_instance_close(set->faces[i].owner);
    free(set->faces);
    free(set);
}

bool xf_fonts_add(XF_FontSet *set, XF_HB *hb) {
    if (!set || set->count>=UINT32_MAX || !hb || !hb->face || !hb->font || !hb->buffer)
        return false;
    XF_Entry *p=reserve(set->faces,&set->capacity,set->count+1,sizeof *p);
    if (!p) return false;
    set->faces=p;
    set->faces[set->count++]=(XF_Entry){hb,NULL};
    return true;
}

XF_GlyphRun *xf_run_create(void) { return calloc(1,sizeof(XF_GlyphRun)); }
void xf_run_trim(XF_GlyphRun *r) {
    if (!r) return;
    xf_browser_forget(r);
    free(r->positions);
    free(r->cells);
    *r=(XF_GlyphRun){0};
}
void xf_run_destroy(XF_GlyphRun *r) { xf_run_trim(r); free(r); }

static void reset(XF_GlyphRun *r) {
    r->fonts=NULL;
    r->cells_used=0;
    r->ready=false;
    r->metrics=(XF_Metrics){0};
}

static bool neutral(hb_script_t s) {
    return s==HB_SCRIPT_INHERITED || s==HB_SCRIPT_COMMON || s==HB_SCRIPT_UNKNOWN;
}

/* Split on extended grapheme boundaries, never on codepoints within one.
 * ICU UText indices on UTF-8 retain the caller's original byte offsets. */
static bool split(XF_GlyphRun *r, const char *line, int32_t len, int32_t start,
                  int32_t end, hb_script_t script) {
    UErrorCode error=U_ZERO_ERROR;
    UText source=UTEXT_INITIALIZER;
    utext_openUTF8(&source,line,len,&error);
    UBreakIterator *it=ubrk_open(UBRK_CHARACTER,"root",NULL,0,&error);
    if (U_SUCCESS(error)) ubrk_setUText(it,&source,&error);
    bool ok=U_SUCCESS(error) && ubrk_isBoundary(it,end) && ubrk_isBoundary(it,start);
    hb_script_t last=HB_SCRIPT_COMMON;
    int32_t offset=start;
    while (ok) {
        XF_Cluster *cells=reserve(r->cells,&r->cell_capacity,r->cells_used+1,sizeof *cells);
        if (!cells) { ok=false; break; }
        r->cells=cells;
        XF_Cluster *c=&cells[r->cells_used];
        *c=(XF_Cluster){.byte=(uint32_t)offset,.script=script};
        if (offset==end) break;
        int32_t next=ubrk_next(it);
        if (next<=offset || next>end) { ok=false; break; }
        if (!script) {
            c->script=last;
            for (int32_t pos=offset;pos<next;) {
                UChar32 cp;
                U8_NEXT(line,pos,next,cp);
                hb_script_t s=hb_unicode_script(hb_unicode_funcs_get_default(),(uint32_t)cp);
                if (!neutral(s)) { c->script=last=s; break; }
            }
        }
        ++r->cells_used;
        offset=next;
    }
    if (!script && ok) {
        last=HB_SCRIPT_COMMON;
        for (size_t i=r->cells_used;i--;) {
            if (neutral(r->cells[i].script)) r->cells[i].script=last;
            else last=r->cells[i].script;
        }
    }
    ubrk_close(it);
    utext_close(&source);
    return ok;
}

/* Unicode TR50 assigns a single orientation to the entire grapheme. An
 * enclosing mark (for example the keycap) overrides a rotated base. */
static bool sideways(uint8_t mode, const uint32_t *cp, size_t n) {
    if (mode!=XF_ORIENT_MIXED) return mode==XF_ORIENT_SIDEWAYS;
    if (u_getIntPropertyValue((UChar32)cp[0],UCHAR_VERTICAL_ORIENTATION)!=U_VO_ROTATED)
        return false;
    for (size_t i=1;i<n;i++)
        if (u_charType((UChar32)cp[i])==U_ENCLOSING_MARK) return false;
    return true;
}

static hb_direction_t shape_direction(hb_direction_t direction, uint32_t flags) {
    if (!(flags&XF_SIDEWAYS)) return direction;
    return direction==HB_DIRECTION_TTB?HB_DIRECTION_LTR:HB_DIRECTION_RTL;
}

static bool choose_face(XF_GlyphRun *r, size_t at, const char *line, const XF_Style *style) {
    XF_Cluster *c=&r->cells[at];
    int32_t begin=(int32_t)c->byte,end=(int32_t)c[1].byte;
    uint32_t stack[32],*cp=stack;
    size_t bytes=(size_t)(end-begin),n=0;
    if (bytes>32 && (bytes>SIZE_MAX/sizeof *cp || !(cp=malloc(bytes*sizeof *cp)))) return false;
    for (int32_t i=begin;i<end;) {
        UChar32 value;
        U8_NEXT(line,i,end,value);
        cp[n++]=(uint32_t)value;
    }
    if (sideways(style->orientation,cp,n)) c->flags|=XF_SIDEWAYS;
    hb_segment_properties_t props={shape_direction(style->direction,c->flags),c->script,
                                   style->language,NULL,NULL};
    XF_Match best=XF_MATCH_MISSING;
    bool ok=true;
    for (size_t i=0;i<r->fonts->count;i++) {
        XF_Entry *entry=&r->fonts->faces[i];
        if (!xf_instance_begin(entry)) { ok=false; break; }
        XF_HB *hb=entry->hb;
        hb_codepoint_t gid=0;
        XF_Match match;
        if (n==1 && hb_font_get_nominal_glyph(hb->font,cp[0],&gid) && gid)
            match=XF_MATCH_FULL;
        else if (n==1 && !u_hasBinaryProperty((UChar32)cp[0],UCHAR_DEFAULT_IGNORABLE_CODE_POINT))
            match=XF_MATCH_MISSING;
        else match=xf_hb_match32(hb->font,hb->buffer,cp,n,&props,style->features,style->count);
        if (!xf_instance_ok(entry) || match==XF_MATCH_ERROR) { ok=false; break; }
        if (match>best) { best=match; c->face=(uint32_t)i; }
        if (best==XF_MATCH_FULL) break;
    }
    if (cp!=stack) free(cp);
    if (best==XF_MATCH_BASE) c->flags|=XF_BASE_ONLY;
    return ok;
}

static size_t cell_at(const XF_GlyphRun *r, size_t from, size_t to, uint32_t byte) {
    while (from+1<to) {
        size_t m=from+(to-from)/2;
        if (r->cells[m].byte<=byte) from=m;
        else to=m;
    }
    return from;
}

static int64_t divide(int64_t span, size_t step, size_t parts) {
    return span/(int64_t)parts*(int64_t)step +
           span%(int64_t)parts*(int64_t)step/(int64_t)parts;
}

/* Fill all logical stops inside this shaped cluster in visual coordinates.
 * Prefer GDEF ligature carets when they form an ordered, complete set. */
static void set_stops(XF_GlyphRun *r, size_t a, size_t z, int64_t left, int64_t right,
                      bool backward, hb_font_t *font, const XF_Position *p) {
    size_t n=z-a;
    unsigned size=0;
    bool gdef=n>1 && font && right>left &&
        hb_ot_layout_get_ligature_carets(font,HB_DIRECTION_LTR,p->id,0,&size,NULL)==n-1;
    for (;;) {
        int64_t last=left;
        size_t step;
        for (step=0;step<=n;step++) {
            int64_t coord=left+divide(right-left,step,n);
            if (gdef && step && step<n) {
                hb_position_t x=0;
                size=1;
                hb_ot_layout_get_ligature_carets(font,HB_DIRECTION_LTR,p->id,
                                                  (unsigned)step-1,&size,&x);
                coord=left+((p->flags&XF_SIDEWAYS)?-(int64_t)p->offset_y:p->offset_x)+x;
                if (size!=1 || coord<last || coord>right) break;
            }
            r->cells[backward?z-step:a+step].caret=last=coord;
        }
        if (step>n) break;
        gdef=false;
    }
}

bool xf_browser_reserve(XF_GlyphRun *r,size_t n) {
    XF_Position *p=reserve(r->positions,&r->capacity,n,sizeof *p);
    if (!p) return false;
    r->positions=p;
    return true;
}

bool xf_browser_span(XF_GlyphRun *r, const char *line, int32_t len,
                    size_t a, size_t z, const XF_Style *s) {
    XF_Cluster *cells=r->cells;
    XF_Cluster first=cells[a];
    uint32_t start=first.byte, end=cells[z].byte;
    XF_Entry *entry=&r->fonts->faces[first.face];
    if (!xf_instance_begin(entry)) return false;
    XF_HB *hb=entry->hb;
    hb_buffer_t *b=hb->buffer;
    const bool back=HB_DIRECTION_IS_BACKWARD(s->direction);
    hb_buffer_reset(b);
    hb_direction_t direction=shape_direction(s->direction,first.flags);
    hb_buffer_set_direction(b,direction);
    hb_buffer_set_script(b,first.script);
    hb_buffer_set_language(b,s->language?s->language:hb_language_from_string("und",-1));
    hb_buffer_set_cluster_level(b,HB_BUFFER_CLUSTER_LEVEL_MONOTONE_GRAPHEMES);
    hb_buffer_set_flags(b,(hb_buffer_flags_t)((!start?HB_BUFFER_FLAG_BOT:0) |
                (end==(uint32_t)len?HB_BUFFER_FLAG_EOT:0) |
                (s->editable?HB_BUFFER_FLAG_PRODUCE_UNSAFE_TO_CONCAT:0)));
    /* Bound the context dependency of an editable span explicitly. Both
     * sides include at least eight complete scalars when available, more
     * than the five used by current HarfBuzz. Keep reported bytes absolute. */
    uint32_t origin=0,limit=(uint32_t)len;
    if (s->editable) {
        if (start>XF_CONTEXT_BYTES) {
            origin=start-XF_CONTEXT_BYTES;
            while (U8_IS_TRAIL(line[origin])) ++origin;
        }
        if (limit-end>XF_CONTEXT_BYTES) {
            limit=end+XF_CONTEXT_BYTES;
            while (U8_IS_TRAIL(line[limit])) --limit;
        }
    }
    hb_buffer_add_utf8(b,line+origin,(int)(limit-origin),start-origin,(int)(end-start));
    bool shaped=hb_shape_full(hb->font,b,s->features,s->count,NULL);
    if (!xf_instance_ok(entry) || !shaped || !hb_buffer_allocation_successful(b)) return false;

    unsigned count;
    const hb_glyph_info_t *info=hb_buffer_get_glyph_infos(b,&count);
    const hb_glyph_position_t *pos=hb_buffer_get_glyph_positions(b,NULL);
    XF_Metrics *m=&r->metrics;
    if (!count || !info || !pos || count>INT_MAX-m->count) return false;
    if (!xf_browser_reserve(r,m->count+count)) return false;
    XF_Position *dst=r->positions+m->count;
    m->count+=count;
    hb_position_t center=0;
    if (first.flags&XF_SIDEWAYS) {
        hb_tag_t tag=HB_OT_TAG_DEFAULT_SCRIPT;
        unsigned n=1;
        hb_ot_tags_from_script_and_language(first.script,s->language,&n,&tag,NULL,NULL);
        hb_ot_layout_get_baseline_with_fallback(hb->font,HB_OT_LAYOUT_BASELINE_TAG_IDEO_EMBOX_CENTRAL,
                                                 direction,tag,HB_OT_TAG_DEFAULT_LANGUAGE,&center);
    }
    for (unsigned i=0;i<count;i++) {
        if (info[i].cluster<start-origin || info[i].cluster>=end-origin) return false;
        size_t at=cell_at(r,a,z,info[i].cluster+origin);
        unsigned flags=hb_glyph_info_get_glyph_flags(info+i);
        dst[i]=(XF_Position){.face=first.face,.id=info[i].codepoint,
            .start=cells[at].byte, .flags=flags&(XF_UNSAFE_BREAK|XF_UNSAFE_CONCAT),
            .advance_x=pos[i].x_advance,.advance_y=pos[i].y_advance,
            .offset_x=pos[i].x_offset,.offset_y=pos[i].y_offset};
        if (first.flags&XF_SIDEWAYS) {
            /* Rotate the shaped horizontal span around its central baseline.
             * HarfBuzz y is positive upwards, so (x,y) becomes (y,-x). */
            int64_t x=(int64_t)pos[i].y_offset-center;
            if (x<INT32_MIN || x>INT32_MAX || pos[i].x_advance==INT32_MIN ||
                pos[i].x_offset==INT32_MIN) return false;
            dst[i].advance_x=pos[i].y_advance;
            dst[i].advance_y=-pos[i].x_advance;
            dst[i].offset_x=(int32_t)x;
            dst[i].offset_y=-pos[i].x_offset;
            dst[i].flags|=XF_SIDEWAYS;
        }
    }
    /* The following distinct logical cluster defines the half-open range,
     * regardless of which direction HarfBuzz used for its output. */
    uint32_t next=end;
    for (unsigned j=0;j<count;j++) {
        unsigned i=back?j:count-1-j;
        dst[i].end=next;
        if (j+1==count || dst[back?i+1:i-1].start!=dst[i].start) next=dst[i].start;
    }
    return xf_instance_ok(entry);
}

bool xf_browser_place(XF_GlyphRun *r,const char *line,int32_t len,size_t a,size_t z,
                      const XF_Style *s,size_t first) {
    XF_Cluster *cells=r->cells;
    uint32_t end=cells[z].byte;
    XF_Entry *entry=&r->fonts->faces[cells[a].face];
    XF_HB *hb=entry->hb;
    XF_Metrics *m=&r->metrics;
    const bool back=HB_DIRECTION_IS_BACKWARD(s->direction);
    const bool vertical=HB_DIRECTION_IS_VERTICAL(s->direction);
    XF_Position *dst=r->positions+first;
    unsigned count=(unsigned)(m->count-first);
    FT_Size_Metrics fm=hb->face->size->metrics;
    if (xf_fixed_color(hb->face)) {
        int size26;
        hb_font_get_scale(hb->font,NULL,&size26);
        XF_DesignMetrics units=xf_ft_line_units(hb->face);
        fm.ascender=FT_MulDiv(units.ascent,size26,units.em);
        fm.descender=FT_MulDiv(units.descent,size26,units.em);
        fm.height=FT_MulDiv(units.height,size26,units.em);
    }
    if (fm.ascender>m->ascent) m->ascent=(int32_t)fm.ascender;
    if (fm.descender<m->descent) m->descent=(int32_t)fm.descender;
    if (fm.height>m->line_height) m->line_height=(int32_t)fm.height;
    bool shared=false;
    for (unsigned i=0;i<count;) {
        size_t begin=cell_at(r,a,z,dst[i].start);
        size_t stop=dst[i].end==end?z:cell_at(r,a,z,dst[i].end);
        if (stop<=begin) return false;
        int64_t left=vertical?-m->advance_y:m->advance_x;
        unsigned j=i;
        uint32_t state=0;
        while (j<count && dst[j].start==dst[i].start) {
            if (!dst[j].id) state|=XF_MISSING;
            m->advance_x+=dst[j].advance_x;
            m->advance_y+=dst[j].advance_y;
            ++j;
        }
        for (size_t k=begin;k<stop;k++) state|=cells[k].flags;
        if (state&XF_MISSING) ++m->missing;
        if (state&XF_BASE_ONLY) ++m->degraded;
        for (unsigned k=i;k<j;k++) dst[k].flags|=state;
        set_stops(r,begin,stop,left,vertical?-m->advance_y:m->advance_x,back,
                  (!vertical || (dst[i].flags&XF_SIDEWAYS)) && j==i+1 ? hb->font : NULL,&dst[i]);
        if (begin>a && stop==begin+1 && cells[begin].caret==cells[stop].caret &&
            (dst[i].flags&XF_UNSAFE_BREAK)) {
            int32_t offset=(int32_t)cells[begin].byte;
            UChar32 cp;
            U8_NEXT(line,offset,len,cp);
            if (u_isalpha(cp)) { cells[begin].flags|=XF_UNSAFE_BREAK; shared=true; }
        }
        i=j;
    }
    /* Naskh fonts can keep a zero-advance letter in a separate unsafe
     * cluster inside lam-alef. Share the advance for caret stops only,
     * without inventing width for format characters or changing glyphs. */
    if (shared) for (size_t k=a+1;k<z;) {
        if (!(cells[k].flags&XF_UNSAFE_BREAK)) { ++k; continue; }
        size_t prev=k-1;
        while (k<z && (cells[k].flags&XF_UNSAFE_BREAK)) ++k;
        int64_t start=cells[prev].caret,span=cells[k].caret-start;
        for (size_t j=prev+1;j<k;j++) cells[j].caret=start+divide(span,j-prev,k-prev);
    }
    return xf_instance_ok(entry);
}

static bool segment(XF_GlyphRun *r,const char *line,int32_t len,size_t a,size_t z,
                    const XF_Style *s,XF_Change *edit) {
    size_t first=r->metrics.count;
    if (!edit || !xf_browser_reuse(r,len,a,z,s,edit)) {
        if (edit) edit->stats.shaped_bytes+=r->cells[z].byte-r->cells[a].byte;
        if (!xf_browser_span(r,line,len,a,z,s)) return false;
    }
    return xf_browser_place(r,line,len,a,z,s,first);
}

bool xf_run_shape(XF_GlyphRun *r, XF_FontSet *fonts, const char *line, size_t bytes,
                  size_t start, size_t length, const XF_Style *style) {
    if (!r) return false;
    xf_browser_forget(r);
    reset(r);
    if (!fonts || !fonts->count || !line || bytes>INT_MAX || start>bytes ||
        length>bytes-start || !style || !HB_DIRECTION_IS_VALID(style->direction) ||
        style->orientation>XF_ORIENT_SIDEWAYS ||
        (style->orientation && !HB_DIRECTION_IS_VERTICAL(style->direction)) ||
        (style->count && !style->features)) return false;
    for (unsigned i=0;i<style->count;i++)
        if (style->features[i].start!=0 || style->features[i].end!=HB_FEATURE_GLOBAL_END)
            return false;
    int32_t len=(int32_t)bytes;
    for (int32_t i=0;i<len;) {
        UChar32 cp;
        U8_NEXT(line,i,len,cp);
        if (cp<0) return false;
    }
    if (!xf_browser_prepare(r,fonts,line,len,(int32_t)start,(int32_t)(start+length),style,NULL) ||
        !xf_browser_segments(r,line,len,style,NULL) ||
        (style->editable && length==bytes && !xf_browser_record(r,line,bytes,style))) {
        reset(r);
        return false;
    }
    r->ready=true;
    return true;
}

bool xf_browser_prepare(XF_GlyphRun *r,XF_FontSet *fonts,const char *line,int32_t len,
                        int32_t start,int32_t end,const XF_Style *style,
                        XF_Change *edit) {
    reset(r);
    r->fonts=fonts;
    if (!split(r,line,len,start,end,style->script)) return false;
    size_t left=0,right=r->cells_used;
    /* Reuse coverage only if ICU still gives us the same script and the
     * complete grapheme belongs to an unchanged part of the string. */
    if (edit && edit->old) {
        const XF_GlyphRun *old=edit->old;
        const XF_Cluster *a=old->cells;
        XF_Cluster *b=r->cells;
        size_t n=old->cells_used;
        while (left<right && left<n && b[left+1].byte<=edit->prefix &&
               b[left+1].byte==a[left+1].byte && b[left].script==a[left].script) {
            b[left].face=a[left].face;
            b[left].flags=a[left].flags&(XF_BASE_ONLY|XF_SIDEWAYS);
            ++left;
        }
        for (size_t j=n;right>left && j>left;--j,--right) {
            size_t tail=(size_t)len-b[right-1].byte;
            if (tail>edit->suffix || tail!=a[n].byte-a[j-1].byte || b[right-1].script!=a[j-1].script) break;
            b[right-1].face=a[j-1].face;
            b[right-1].flags=a[j-1].flags&(XF_BASE_ONLY|XF_SIDEWAYS);
        }
        edit->left_cells=left;
        edit->right_cells=right;
    }
    for (size_t i=left;i<right;i++) if (!choose_face(r,i,line,style)) return false;
    return true;
}

bool xf_browser_segments(XF_GlyphRun *r,const char *line,int32_t len,const XF_Style *style,XF_Change *edit) {
    r->metrics=(XF_Metrics){0};
    if (HB_DIRECTION_IS_BACKWARD(style->direction)) {
        for (size_t z=r->cells_used;z;) {
            size_t a=z-1;
            while (a && xf_same_span(r->cells[a-1],r->cells[a])) --a;
            if (!segment(r,line,len,a,z,style,edit)) return false;
            z=a;
        }
    } else {
        for (size_t a=0;a<r->cells_used;) {
            size_t z=a+1;
            while (z<r->cells_used && xf_same_span(r->cells[a],r->cells[z])) ++z;
            if (!segment(r,line,len,a,z,style,edit)) return false;
            a=z;
        }
    }
    return true;
}

XF_Metrics xf_run_metrics(const XF_GlyphRun *r) { return r?r->metrics:(XF_Metrics){0}; }
const XF_Position *xf_run_at(const XF_GlyphRun *r, size_t i) {
    return r && i<r->metrics.count ? r->positions+i : NULL;
}

/* Keep the ordinary borrowed-slot lifetime, including for fixed color
 * strikes. A right-angle turn permutes pixels without filtering them. */
static bool turn_bitmap(FT_Face face) {
    FT_GlyphSlot slot=face->glyph;
    FT_Bitmap *b=&slot->bitmap;
    if (!b->rows || !b->width) return true;
    unsigned unit=b->pixel_mode==FT_PIXEL_MODE_BGRA?4:1;
    if ((unit==1 && b->pixel_mode!=FT_PIXEL_MODE_GRAY) || !b->buffer ||
        b->pitch<=0 || b->width>(unsigned)b->pitch/unit || b->rows>SIZE_MAX/(size_t)b->pitch ||
        b->rows>INT_MAX/unit || b->width>LONG_MAX/(b->rows*unit) ||
        slot->bitmap_left==INT_MIN || slot->bitmap_top<INT_MIN+(int)b->rows ||
        FT_GlyphSlot_Own_Bitmap(slot)) return false;
    int pitch=(int)(b->rows*unit);
    FT_Memory mem=face->memory;
    uint8_t *dst=mem->alloc(mem,(long)pitch*b->width);
    if (!dst) return false;
    for (unsigned y=0;y<b->rows;y++) {
        const uint8_t *src=b->buffer+(size_t)y*b->pitch;
        size_t offset=(size_t)(b->rows-1-y)*unit;
        if (unit==1) {
            for (unsigned x=0;x<b->width;x++) dst[(size_t)x*pitch+offset]=src[x];
        } else {
            for (unsigned x=0;x<b->width;x++) memcpy(dst+(size_t)x*pitch+offset,src+x*4,4);
        }
    }
    FT_Bitmap rotated=*b;
    rotated.width=b->rows; rotated.rows=b->width;
    rotated.pitch=pitch; rotated.buffer=dst;
    int left=slot->bitmap_top-(int)b->rows;
    slot->bitmap_top=-slot->bitmap_left;
    slot->bitmap_left=left;
    FT_Bitmap_Done(slot->library,b);
    *b=rotated;
    return true;
}

bool xf_run_raster(const XF_GlyphRun *r, size_t i, XF_Glyph *g) {
    if (!g) return false;
    *g=(XF_Glyph){0};
    const XF_Position *p=xf_run_at(r,i);
    if (!p) return false;
    XF_Entry *entry=&r->fonts->faces[p->face];
    if (!xf_instance_begin(entry)) return false;
    bool raster=xf_hb_raster(entry->hb,p->id,g);
    if (raster && (p->flags&XF_SIDEWAYS)) {
        raster=turn_bitmap(entry->hb->face);
        FT_GlyphSlot slot=entry->hb->face->glyph;
        g->left=slot->bitmap_left; g->top=slot->bitmap_top;
        g->width=slot->bitmap.width; g->height=slot->bitmap.rows;
        g->mask=slot->bitmap.buffer;
    }
    if (!xf_instance_ok(entry) || !raster) {
        *g=(XF_Glyph){0};
        return false;
    }
    g->cluster=p->start;
    g->advance=p->advance_x;
    g->offset_x=p->offset_x;
    g->offset_y=p->offset_y;
    return true;
}
bool xf_run_bitmap(const XF_GlyphRun *r, size_t i, uint16_t palette,
                   uint32_t foreground, XF_Bitmap *out) {
    if (!out) return false;
    *out=(XF_Bitmap){0};
    const XF_Position *p=xf_run_at(r,i);
    if (!p) return false;
    XF_Entry *entry=r->fonts->faces+p->face;
    if (!xf_instance_begin(entry)) return false;
    FT_Face face=entry->hb->face;
    int size26=face->size->metrics.y_ppem*64;
    if (xf_fixed_color(face)) hb_font_get_scale(entry->hb->font,NULL,&size26);
    FT_Error e=xf_ft_paint_font(face,entry->hb->font,p->id,size26,false,palette,foreground);
    if (!e && (p->flags&XF_SIDEWAYS) && !turn_bitmap(face)) e=FT_Err_Invalid_Glyph_Format;
    if (!xf_instance_ok(entry) || e) return false;
    FT_GlyphSlot slot=face->glyph;
    FT_Bitmap b=slot->bitmap;
    XF_PixelFormat format=b.pixel_mode==FT_PIXEL_MODE_BGRA?XF_BGRA:XF_A8;
    if (b.width && b.rows && (!b.buffer || (format==XF_A8 && b.pixel_mode!=FT_PIXEL_MODE_GRAY) ||
        b.pitch<=0 || b.width>(unsigned)b.pitch/format || b.rows>SIZE_MAX/(size_t)b.pitch)) return false;
    *out=(XF_Bitmap){b.buffer,b.width,b.rows,b.pitch>0?(size_t)b.pitch:0,
                     slot->bitmap_left,slot->bitmap_top,format};
    return true;
}
bool xf_run_caret(const XF_GlyphRun *r, uint32_t byte, int64_t *pos) {
    if (!r || !r->ready || !pos) return false;
    const XF_Cluster *c=r->cells+cell_at(r,0,r->cells_used+1,byte);
    if (c->byte!=byte) return false;
    *pos=c->caret;
    return true;
}
bool xf_run_hit(const XF_GlyphRun *r, int64_t pos, uint32_t *byte) {
    if (!r || !r->ready || !byte) return false;
    uint64_t best=UINT64_MAX;
    for (size_t i=0;i<=r->cells_used;i++) {
        int64_t x=r->cells[i].caret;
        uint64_t dist=x>pos?(uint64_t)x-(uint64_t)pos:(uint64_t)pos-(uint64_t)x;
        if (!i || dist<best) { *byte=r->cells[i].byte; best=dist; }
    }
    return true;
}
