/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "paint.h"
#include "svg_render.h"
#include "sfnt_bytes.h"
#include <limits.h>
#include FT_TRUETYPE_TABLES_H

typedef struct {
    FT_Face face;
    uint32_t glyph;
    FT_Error error;
} Target;

/* FreeType may already retain the SVG table. Requesting it from HarfBuzz
 * as well duplicates the entire table on a streamed face. Read just the
 * document directory and the active range through the face's SFNT stream. */
typedef struct {
    FT_Memory memory;
    XF_SvgDoc *doc;
    uint8_t *raw;
    uint32_t base, offset, length;
    unsigned count;
    uint8_t records[];
} Cache;
static hb_user_data_key_t key;
#define SVG_TAG FT_MAKE_TAG('S','V','G',' ')

bool xf_ft_has_svg(FT_Face ft) {
    FT_ULong length=0;
    return FT_IS_SFNT(ft) && !FT_Load_Sfnt_Table(ft,SVG_TAG,0,NULL,&length) && length>=12;
}

static void release_document(Cache *c) {
    xf_svg_close(c->doc);
    if (c->raw) c->memory->free(c->memory,c->raw);
    c->raw=NULL;
    c->doc=NULL;
    c->length=0;
}

static void discard(void *user) {
    Cache *c=user;
    release_document(c);
    c->memory->free(c->memory,c);
}

static FT_Error read_at(FT_Face ft, uint32_t offset, uint8_t *out, unsigned length) {
    FT_ULong n=length;
    FT_Error e=FT_Load_Sfnt_Table(ft,SVG_TAG,(FT_Long)offset,out,&n);
    return e?e:n==length?FT_Err_Ok:FT_Err_Invalid_Stream_Read;
}

static FT_Error directory(FT_Face ft, hb_font_t *source, Cache **out) {
    FT_ULong size=0;
    FT_Error e=FT_Load_Sfnt_Table(ft,SVG_TAG,0,NULL,&size);
    if (e) return e;
    if (size<12 || size>LONG_MAX || size>UINT32_MAX) return FT_Err_Unimplemented_Feature;
    uint8_t header[10];
    if ((e=read_at(ft,0,header,10))) return e;
    uint32_t base=read32(header+2);
    if (read16(header) || base<10 || base>size-2) return FT_Err_Unimplemented_Feature;
    if ((e=read_at(ft,base,header,2))) return e;
    unsigned count=read16(header), bytes=count*12;
    if (!count || bytes>size-base-2) return FT_Err_Unimplemented_Feature;
    Cache *c=ft->memory->alloc(ft->memory,(long)(sizeof *c+bytes));
    if (!c) return FT_Err_Out_Of_Memory;
    *c=(Cache){.memory=ft->memory,.base=base,.count=count};
    e=read_at(ft,base+2,c->records,bytes);
    unsigned last=0;
    for (unsigned i=0;!e && i<count;i++) {
        const uint8_t *p=c->records+12*i;
        uint32_t start=read16(p),end=read16(p+2),offset=read32(p+4),n=read32(p+8);
        if (start>end || (i && start<=last) || offset<bytes+2 ||
            offset>size-base || !n || n>size-base-offset) e=FT_Err_Unimplemented_Feature;
        last=end;
    }
    if (!e && source && !hb_font_set_user_data(source,&key,c,discard,false))
        e=FT_Err_Out_Of_Memory;
    if (e) { discard(c); return e; }
    *out=c;
    return FT_Err_Ok;
}

static FT_Error lookup(FT_Face ft, Cache *c, uint32_t id) {
    unsigned lo=0,hi=c->count;
    while (lo<hi) {
        unsigned mid=(lo+hi)/2;
        const uint8_t *p=c->records+mid*12;
        if (id<read16(p)) hi=mid;
        else if (id>read16(p+2)) lo=mid+1;
        else {
            /* Different ranges may share exactly the same document. */
            uint32_t offset=c->base+read32(p+4),n=read32(p+8);
            if (n<2 || n>XF_SVG_MAX_DOC) return FT_Err_Unimplemented_Feature;
            if (c->offset!=offset || c->length!=n) {
                release_document(c);
                uint8_t *data=c->memory->alloc(c->memory,n);
                if (!data) return FT_Err_Out_Of_Memory;
                FT_Error e=read_at(ft,offset,data,n);
                if (e) { c->memory->free(c->memory,data); return e; }
                int result=xf_svg_open(data,n,ft->units_per_EM,&c->doc);
                if (!c->doc || (data[0]==0x1f && data[1]==0x8b))
                    c->memory->free(c->memory,data);
                else c->raw=data;
                if (result==XF_SVG_NOMEM) return FT_Err_Out_Of_Memory;
                c->offset=offset;
                c->length=n;
            }
            return c->doc?FT_Err_Ok:FT_Err_Unimplemented_Feature;
        }
    }
    return FT_Err_Unimplemented_Feature;
}

static uint8_t *surface(void *user, int left, int top, unsigned width, unsigned height) {
    Target *t=user;
    t->error=xf_paint_buffer(t->face,t->glyph,left,top,width,height);
    return t->error?NULL:t->face->glyph->bitmap.buffer;
}

FT_Error xf_otsvg(FT_Face ft, hb_font_t *source, uint32_t id, int32_t size26,
                  uint32_t foreground) {
    Cache *c=source?hb_font_get_user_data(source,&key):NULL;
    FT_Error e=c?FT_Err_Ok:directory(ft,source,&c);
    if (e) return e;
    e=lookup(ft,c,id);
    Target target={ft,id,FT_Err_Ok};
    int result=e?XF_SVG_SKIP:xf_svg_render(c->doc,id,size26,foreground,surface,&target);
    if (!source) discard(c);
    if (e) return e;
    if (target.error) return target.error;
    if (result==XF_SVG_LIMIT) return FT_Err_Invalid_Pixel_Size;
    if (result==XF_SVG_NOMEM) return FT_Err_Out_Of_Memory;
    return result==XF_SVG_OK?FT_Err_Ok:FT_Err_Unimplemented_Feature;
}
