/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "browser_internal.h"
#include "xfont_color.h"
#ifdef XF_SYSTEM_ENABLED
#include "xfont_system.h"
#endif
#include <hb-ot.h>
#include "xfont_axes.h"
#include FT_MODULE_H
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct XF_Face {
    const uint8_t *memory;
    XF_Stream stream;
    FILE *file;
    XF_Limits limits;
    XF_SourceInfo info;
    XF_SourceStatus error;
    XF_FaceUsage usage;
    struct FT_MemoryRec_ allocator;
    FT_Library library;
};

typedef struct XF_Instance {
    XF_Face *source;
    FT_StreamRec stream;
    FT_Face face;
    XF_HB hb;
    bool owns_source, failed;
} XF_Instance;

/* A failed lazy table load can be memoized by the backend. Keep it from
 * silently turning into a successful missing-glyph result on later calls. */
bool xf_instance_begin(XF_Entry *entry) {
    XF_Instance *i=entry->owner;
    if (!i) return true;
    if (i->failed) return false;
    i->source->error=XF_SOURCE_OK;
    return true;
}
bool xf_instance_ok(XF_Entry *entry) {
    XF_Instance *i=entry->owner;
    if (!i) return true;
    if (i->source->error) i->failed=true;
    return !i->failed;
}

/* The budget follows this FreeType library through lazy table loads and
 * rasterization. Account for our own allocation headers, including resize. */
typedef union { max_align_t alignment; size_t bytes; } Block;
static void *resize(FT_Memory m, long old_size, long size, void *data) {
    (void)old_size;
    XF_Face *s=m->user;
    Block *b=data?(Block *)data-1:NULL;
    size_t base=s->usage.current-(b?b->bytes:0);
    if (!size) { free(b); s->usage.current=base; return NULL; }
    if (size<0 || (size_t)size>SIZE_MAX-sizeof(Block)) { s->error=XF_SOURCE_LIMIT; return NULL; }
    size_t bytes=(size_t)size+sizeof(Block),budget=s->limits.freetype_bytes;
    if (bytes>SIZE_MAX-base || (budget && base+bytes>budget)) {
        s->error=XF_SOURCE_LIMIT;
        return NULL;
    }
    Block *p=realloc(b,bytes);
    if (!p) { s->error=XF_SOURCE_MEMORY; return NULL; }
    s->usage.current=base+bytes;
    if (s->usage.current>s->usage.peak) s->usage.peak=s->usage.current;
    p->bytes=bytes;
    return p+1;
}
static void *allocate(FT_Memory m, long size) { return resize(m,0,size,NULL); }
static void release(FT_Memory m, void *data) { (void)resize(m,0,0,data); }

static size_t file_read(void *f, uint64_t start, void *dst, size_t count) {
    if (start>LONG_MAX || fseek(f,(long)start,SEEK_SET)) return 0;
    return fread(dst,1,count,f);
}

static unsigned long read_at(FT_Stream stream,unsigned long offset,unsigned char *dst,unsigned long n) {
    XF_Face *s=stream->descriptor.pointer;
    if (!n) return offset>stream->size;
    if (offset>=stream->size) return 0;
    if (n>stream->size-offset) n=stream->size-offset;
    size_t done=0;
    while (done<n) {
        size_t got=s->stream.read(s->stream.context,offset+done,dst+done,n-done);
        if (!got || got>n-done) { s->error=XF_SOURCE_IO; break; }
        done+=got;
        s->usage.bytes_read+=got;
    }
    return (unsigned long)done;
}

static FT_StreamRec stream_for(XF_Face *s) {
    return (FT_StreamRec){.size=(unsigned long)s->stream.bytes,.read=read_at,.descriptor={.pointer=s}};
}

bool xf_face_close(XF_Face *s) {
    if (!s) return true;
    if (s->usage.instances) return false;
    if (s->library) FT_Done_Library(s->library);
    if (s->file) fclose(s->file);
    free(s);
    return true;
}
XF_FaceUsage xf_face_usage(const XF_Face *s) { return s?s->usage:(XF_FaceUsage){0}; }

static XF_SourceStatus open_source(XF_Face **out,const uint8_t *data,XF_Stream src,XF_Limits limits) {
    if (!out) return XF_SOURCE_INVALID;
    *out=NULL;
    if ((!data && !src.read) || !src.bytes) return XF_SOURCE_INVALID;
    if (src.bytes>LONG_MAX || (limits.input_bytes && src.bytes>limits.input_bytes)) return XF_SOURCE_LIMIT;
    XF_Face *s=calloc(1,sizeof *s);
    if (!s) return XF_SOURCE_MEMORY;
    s->stream=src;
    s->memory=data;
    s->usage.input=src.bytes;
    s->limits=limits;
    uint8_t head[48];
    size_t n=src.bytes<48?(size_t)src.bytes:48;
    if (!data) {
        FT_StreamRec stream=stream_for(s);
        if (read_at(&stream,0,head,(unsigned long)n)!=n) { free(s); return XF_SOURCE_IO; }
    }
    XF_SourceStatus status=xf_font_header(data?data:head,n,src.bytes,limits.sfnt_bytes,&s->info);
    if (status!=XF_SOURCE_OK) { free(s); return status; }
    s->allocator=(struct FT_MemoryRec_){s,allocate,release,resize};
    FT_Error error=FT_New_Library(&s->allocator,&s->library);
    if (!error) FT_Add_Default_Modules(s->library);
    if (error || s->error) {
        status=s->error?s->error:XF_SOURCE_MEMORY;
        xf_face_close(s);
        return status;
    }
    *out=s;
    return XF_SOURCE_OK;
}

XF_SourceStatus xf_face_memory(XF_Face **out,const void *data,size_t n,XF_Limits limits) {
    return open_source(out,data,(XF_Stream){.bytes=n},limits);
}
XF_SourceStatus xf_face_stream(XF_Face **out,XF_Stream src,XF_Limits limits) {
    return open_source(out,NULL,src,limits);
}
XF_SourceStatus xf_face_path(XF_Face **out,const char *path,XF_Limits limits) {
    if (!out) return XF_SOURCE_INVALID;
    *out=NULL;
    if (!path || !*path) return XF_SOURCE_INVALID;
    FILE *file=fopen(path,"rb");
    if (!file) return XF_SOURCE_IO;
    long n=fseek(file,0,SEEK_END)?-1:ftell(file);
    if (n<=0) { fclose(file); return XF_SOURCE_IO; }
    XF_SourceStatus status=xf_face_stream(out,(XF_Stream){(uint64_t)n,file,file_read},limits);
    if (status!=XF_SOURCE_OK) fclose(file);
    else (*out)->file=file;
    return status;
}

void xf_instance_close(XF_Instance *i) {
    if (!i) return;
    XF_Face *s=i->source;
    xf_hb_close(&i->hb);
    if (i->face) FT_Done_Face(i->face);
    --s->usage.instances;
    if (i->owns_source) xf_face_close(s);
    free(i);
}

static XF_SourceStatus configure(XF_Instance *i,const XF_FontSpec *spec) {
    XF_Face *s=i->source;
    FT_Error err;
    if (s->memory)
        err=FT_New_Memory_Face(s->library,s->memory,(FT_Long)s->usage.input,spec->index,&i->face);
    else {
        i->stream=stream_for(s);
        FT_Open_Args args={.flags=FT_OPEN_STREAM,.stream=&i->stream};
        err=FT_Open_Face(s->library,&args,spec->index,&i->face);
    }
    if (err) return err==FT_Err_Unknown_File_Format || err==FT_Err_Unimplemented_Feature?
                       XF_SOURCE_UNSUPPORTED:XF_SOURCE_INVALID;
    FT_Face f=i->face;
    if (s->limits.sfnt_bytes && f->stream && f->stream->size>s->limits.sfnt_bytes) return XF_SOURCE_LIMIT;
    if (FT_Select_Charmap(f,FT_ENCODING_UNICODE)) return XF_SOURCE_UNSUPPORTED;
    if (spec->count) {
        XF_Axes axes;
        FT_Fixed coords[XF_MAX_AXES];
        if (xf_ft_axes(f,&axes)) return XF_SOURCE_UNSUPPORTED;
        xf_design_default(&axes,coords);
        for (unsigned a=0;a<spec->count;a++) {
            hb_variation_t v=spec->variations[a];
            if (!isfinite(v.value)) return XF_SOURCE_INVALID;
            /* Registered axes unknown to this fallback face have no effect. */
            xf_design_set(&axes,coords,v.tag,v.value);
        }
        if (xf_ft_design(f,&axes,coords)) return XF_SOURCE_INVALID;
    }
    if (xf_ft_size(f,(int32_t)spec->size_26_6)) return XF_SOURCE_UNSUPPORTED;
    if (!xf_hb_init(&i->hb,f)) return XF_SOURCE_MEMORY;
    if (xf_fixed_color(f)) {
        hb_ot_font_set_funcs(i->hb.font);
        xf_hb_fixed_size(i->hb.font,(int32_t)spec->size_26_6);
    }
    return XF_SOURCE_OK;
}

XF_SourceStatus xf_fonts_add_face(XF_FontSet *set, XF_Face *s, const XF_FontSpec *spec) {
    if (!set || !s || !spec || !spec->size_26_6 || spec->size_26_6>4096*64 ||
        spec->index>0xffff || (s->info.face_count && spec->index>=s->info.face_count) ||
        spec->count>XF_MAX_AXES || (spec->count && !spec->variations)) return XF_SOURCE_INVALID;
    XF_Instance *i=calloc(1,sizeof *i);
    if (!i) return XF_SOURCE_MEMORY;
    i->source=s;
    ++s->usage.instances;
    s->error=XF_SOURCE_OK;
    XF_SourceStatus result=configure(i,spec);
    if (s->error) result=s->error;
    if (result==XF_SOURCE_OK && !xf_fonts_add(set,&i->hb)) result=XF_SOURCE_MEMORY;
    if (result!=XF_SOURCE_OK) { xf_instance_close(i); return result; }
    set->faces[set->count-1].owner=i;
    return result;
}

static XF_SourceStatus take(XF_FontSet *set,XF_Face *s,uint32_t index,uint32_t px) {
    XF_FontSpec spec={.size_26_6=px*64,.index=index};
    XF_SourceStatus status=xf_fonts_add_face(set,s,&spec);
    if (status!=XF_SOURCE_OK) { xf_face_close(s); return status; }
    set->faces[set->count-1].owner->owns_source=true;
    return XF_SOURCE_OK;
}
XF_SourceStatus xf_fonts_load_path(XF_FontSet *set,const char *path,uint32_t px) {
    if (!set || !px || px>4096) return XF_SOURCE_INVALID;
    XF_Face *s=NULL;
    XF_SourceStatus status=xf_face_path(&s,path,(XF_Limits){0});
    return status==XF_SOURCE_OK?take(set,s,0,px):status;
}
XF_SourceStatus xf_fonts_load_local(XF_FontSet *set,const char *name,size_t n,uint32_t px,XF_Limits limits) {
    if (!set || !px || px>4096 || !name || !n) return XF_SOURCE_INVALID;
#ifdef XF_SYSTEM_ENABLED
    XF_SystemFont m;
    XF_SourceStatus status=xf_system_open(&m,name,n);
    if (status!=XF_SOURCE_OK) return status;
    XF_Face *s=NULL;
    status=xf_face_stream(&s,(XF_Stream){m.bytes,m.file,file_read},limits);
    if (status!=XF_SOURCE_OK) { fclose(m.file); return status; }
    s->file=m.file;
    return take(set,s,m.index,px);
#else
    (void)limits;
    return XF_SOURCE_UNSUPPORTED;
#endif
}
bool xf_fonts_add_path(XF_FontSet *set,const char *path,uint32_t px) {
    return xf_fonts_load_path(set,path,px)==XF_SOURCE_OK;
}
