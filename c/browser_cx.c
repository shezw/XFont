/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "xfont_browser.h"
#include "xfont_axes.h"
#include <limits.h>
#include <string.h>

/* Keep generated CX layouts private. All arguments crossing this boundary
 * are scalar values, borrowed byte ranges or opaque handles. */
void *xf_cx_face_file(const char *path,size_t input,size_t sfnt,size_t heap,uint32_t *status) {
    XF_Face *face=NULL;
    *status=xf_face_path(&face,path,(XF_Limits){input,sfnt,heap});
    return face;
}
void *xf_cx_face_memory(const uint8_t *data,size_t size,size_t sfnt,size_t heap,uint32_t *status) {
    XF_Face *face=NULL;
    *status=xf_face_memory(&face,data,size,(XF_Limits){0,sfnt,heap});
    return face;
}
bool xf_cx_face_close(void *face) { return xf_face_close(face); }
size_t xf_cx_face_peak(void *face) { return xf_face_usage(face).peak; }
uint32_t xf_cx_attach(void *set,void *face,uint32_t px,uint32_t index,const uint8_t *axes,size_t n) {
    if (!px || px>4096 || n>INT_MAX) return XF_SOURCE_INVALID;
    hb_variation_t values[XF_MAX_AXES];
    XF_FontSpec spec={.size_26_6=px*64,.index=index,.variations=values};
    for (size_t i=0;i<n;) {
        size_t end=i;
        while (end<n && axes[end]!=',') ++end;
        if (end==i || end+1==n || spec.count==XF_MAX_AXES ||
            !hb_variation_from_string((const char *)axes+i,(int)(end-i),values+spec.count))
            return XF_SOURCE_INVALID;
        ++spec.count;
        i=end+1;
    }
    return xf_fonts_add_face(set,face,&spec);
}
void *xf_cx_set(void) { return xf_fonts_create(); }
void xf_cx_set_close(void *p) { xf_fonts_destroy(p); }
uint32_t xf_cx_add(void *p, const char *path, uint32_t px) { return xf_fonts_load_path(p,path,px); }
uint32_t xf_cx_local(void *p,const uint8_t *name,size_t n,uint32_t px,size_t input,size_t sfnt,size_t heap) {
    return xf_fonts_load_local(p,(const char *)name,n,px,(XF_Limits){input,sfnt,heap});
}
void *xf_cx_run(void) { return xf_run_create(); }
void xf_cx_run_trim(void *p) { xf_run_trim(p); }
void xf_cx_run_close(void *p) { xf_run_destroy(p); }

static void metrics(void *run,size_t *count,size_t *missing,size_t *degraded,
                    int64_t *dx,int64_t *dy,int32_t *ascent,int32_t *descent,int32_t *height) {
    XF_Metrics m=xf_run_metrics(run);
    *count=m.count; *missing=m.missing; *degraded=m.degraded;
    *dx=m.advance_x; *dy=m.advance_y;
    *ascent=m.ascent; *descent=m.descent; *height=m.line_height;
}

bool xf_cx_edit(void *run,size_t start,size_t remove,const uint8_t *insert,size_t bytes,
                size_t *shaped,size_t *reused,size_t *count,size_t *missing,size_t *degraded,
                int64_t *dx,int64_t *dy,int32_t *ascent,int32_t *descent,int32_t *height) {
    XF_EditStats stats;
    if (!xf_run_edit(run,start,remove,(const char *)insert,bytes,&stats)) return false;
    *shaped=stats.shaped_bytes; *reused=stats.reused_glyphs;
    metrics(run,count,missing,degraded,dx,dy,ascent,descent,height);
    return true;
}

bool xf_cx_shape_oriented(void *run, void *set, const uint8_t *utf8, size_t len,
                 size_t start, size_t bytes, const uint8_t *dir, size_t dir_len,
                 const uint8_t *lang, size_t lang_len, const uint8_t *script, size_t script_len,
                 const uint8_t *features, size_t n, bool editable, uint8_t orientation, size_t *count,
                 size_t *missing, size_t *degraded, int64_t *dx, int64_t *dy,
                 int32_t *ascent, int32_t *descent, int32_t *height) {
    if (dir_len!=3 || lang_len>INT_MAX || (script_len && script_len!=4) || n>INT_MAX) return false;
    hb_direction_t d=hb_direction_from_string((const char *)dir,3);
    if (!HB_DIRECTION_IS_VALID(d) || memcmp(dir,hb_direction_to_string(d),3)) return false;
    XF_Style s={.direction=d,.editable=editable,.orientation=orientation};
    if (lang_len) s.language=hb_language_from_string((const char *)lang,(int)lang_len);
    if (script_len) s.script=hb_script_from_string((const char *)script,4);
    hb_feature_t items[32];
    for (size_t i=0;i<n;) {
        size_t end=i;
        while (end<n && features[end]!=',') ++end;
        if (end==i || end+1==n || s.count==32 ||
            !hb_feature_from_string((const char *)features+i,(int)(end-i),items+s.count))
            return false;
        ++s.count;
        i=end+1;
    }
    s.features=items;
    if (!xf_run_shape(run,set,(const char *)utf8,len,start,bytes,&s)) return false;
    metrics(run,count,missing,degraded,dx,dy,ascent,descent,height);
    return true;
}

bool xf_cx_position(void *run, size_t index, uint32_t *face, uint32_t *id, uint32_t *start,
                    uint32_t *end, uint32_t *flags, int32_t *dx, int32_t *dy,
                    int32_t *ox, int32_t *oy) {
    const XF_Position *p=xf_run_at(run,index);
    if (!p) return false;
    *face=p->face; *id=p->id; *start=p->start; *end=p->end; *flags=p->flags;
    *dx=p->advance_x; *dy=p->advance_y; *ox=p->offset_x; *oy=p->offset_y;
    return true;
}

bool xf_cx_caret(void *run, uint32_t byte, int64_t *pos) { return xf_run_caret(run,byte,pos); }
bool xf_cx_hit(void *run, int64_t pos, uint32_t *byte) { return xf_run_hit(run,pos,byte); }
const uint8_t *xf_cx_bitmap(void *run, size_t index, uint16_t palette, uint32_t foreground,
                           int32_t *left, int32_t *top, size_t *w, size_t *h,
                           size_t *stride, uint32_t *format) {
    static const uint8_t blank=0;
    XF_Bitmap b;
    if (!xf_run_bitmap(run,index,palette,foreground,&b)) return NULL;
    *left=b.left; *top=b.top; *w=b.width; *h=b.height; *stride=b.stride; *format=b.format;
    return b.width && b.height ? b.pixels : &blank;
}
const uint8_t *xf_cx_mask(void *run, size_t index, int32_t *left, int32_t *top,
                          size_t *width, size_t *height) {
    static const uint8_t blank=0;
    XF_Glyph g;
    if (!xf_run_raster(run,index,&g)) return NULL;
    *left=g.left; *top=g.top; *width=g.width; *height=g.height;
    return g.width && g.height ? g.mask : &blank;
}
