/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "svg_render.h"
#include "svg_index.h"
#include <cairo.h>
#include <librsvg/rsvg.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

enum { MAX_DOC=16*1024*1024, MAX_LAYERS=16, LAYER_BYTES=128*1024 };
typedef struct {
    RsvgHandle *svg;
    uint32_t rgb, glyph;
    unsigned bytes;
} Layer;
struct XF_SvgDoc {
    XF_SvgIndex *index;
    uint8_t *unpacked;
    unsigned em, count, bytes;
    Layer layers[MAX_LAYERS];
};

/* Check both lengths before parsing. Only one complete gzip member is
 * accepted, including its CRC and exact uncompressed size. */
static int expand(const uint8_t *data, unsigned *n, uint8_t **out) {
    if (*n<18) return XF_SVG_SKIP;
    const uint8_t *p=data+*n-4;
    uint32_t len=p[0]+(p[1]<<8)+(p[2]<<16)+((uint32_t)p[3]<<24);
    if (len<2 || len>MAX_DOC) return XF_SVG_SKIP;
    *out=malloc(len);
    if (!*out) return XF_SVG_NOMEM;
    z_stream stream={0};
    stream.next_in=(Bytef *)data;
    stream.avail_in=*n;
    stream.next_out=*out;
    stream.avail_out=len;
    int status=inflateInit2(&stream,16+MAX_WBITS);
    if (status==Z_OK) {
        status=inflate(&stream,Z_FINISH);
        inflateEnd(&stream);
    }
    if (status==Z_MEM_ERROR) return XF_SVG_NOMEM;
    if (status!=Z_STREAM_END || stream.avail_in || stream.total_out!=len) return XF_SVG_SKIP;
    *n=len;
    return XF_SVG_OK;
}

/* Opacity groups clip at the outer viewport even with overflow:visible.
 * Place the baseline at its center. Resizing that viewport then allows
 * negative bearings and positive descenders without reparsing the SVG.
 * The original SVG always inherits em x em, independent of paint size. */
static RsvgHandle *framed(const uint8_t *data, unsigned len, unsigned em) {
    if (len>=3 && !memcmp(data,"\xef\xbb\xbf",3)) { data+=3; len-=3; }
    if (len>=6 && !memcmp(data,"<?xml",5) && g_ascii_isspace(data[5])) {
        const char *end=g_strstr_len((const char *)data,len,"?>");
        if (!end) return NULL;
        size_t n=(const uint8_t *)end+2-data;
        data+=n; len-=(unsigned)n;
    }
    char prefix[176];
    int n=snprintf(prefix,sizeof prefix,
        "<svg xmlns=\"http://www.w3.org/2000/svg\"><svg width=\"%u\" height=\"%u\" "
        "x=\"50%%\" y=\"50%%\" overflow=\"visible\">",em,em);
    if (n<0 || (size_t)n>=sizeof prefix) return NULL;
    GInputStream *stream=g_memory_input_stream_new_from_data(prefix,n,NULL);
    g_memory_input_stream_add_data(G_MEMORY_INPUT_STREAM(stream),data,len,NULL);
    g_memory_input_stream_add_data(G_MEMORY_INPUT_STREAM(stream),"</svg></svg>",-1,NULL);
    RsvgHandle *svg=rsvg_handle_new_from_stream_sync(stream,NULL,RSVG_HANDLE_FLAGS_NONE,NULL,NULL);
    g_object_unref(stream);
    return svg;
}

/* Cache a short run of layers from the same source. Weigh by serialized
 * bytes, not pixel area. A single large layer evicts all other layers. */
static Layer *select_layer(XF_SvgDoc *doc, const char *name, uint32_t id) {
    Layer *layers=doc->layers;
    if (!doc->index) return layers;
    for (unsigned i=0;i<doc->count;++i) {
        if (layers[i].glyph!=id) continue;
        Layer hit=layers[i];
        memmove(layers+1,layers,i*sizeof *layers);
        layers[0]=hit;
        return layers;
    }
    GBytes *subset=xf_svg_layer(doc->index,name);
    if (!subset) return NULL;
    gsize len;
    const uint8_t *data=g_bytes_get_data(subset,&len);
    while (doc->count && (doc->count>=MAX_LAYERS || doc->bytes+len>LAYER_BYTES)) {
        Layer *old=layers+--doc->count;
        g_object_unref(old->svg);
        doc->bytes-=old->bytes;
    }
    RsvgHandle *svg=framed(data,(unsigned)len,doc->em);
    g_bytes_unref(subset);
    if (!svg) return NULL;
    memmove(layers+1,layers,doc->count*sizeof *layers);
    layers[0]=(Layer){svg,UINT32_MAX,id,(unsigned)len};
    doc->count++;
    doc->bytes+=(unsigned)len;
    return layers;
}

int xf_svg_render(XF_SvgDoc *doc, uint32_t id, int32_t size26, uint32_t rgb,
                  XF_SvgTarget target, void *user) {
    if (!doc || !target || size26<=0) return XF_SVG_SKIP;
    unsigned em=doc->em;
    char layer[24];
    snprintf(layer,sizeof layer,"#glyph%u",(unsigned)id);
    Layer *entry=select_layer(doc,layer+1,id);
    if (!entry) return XF_SVG_SKIP;
    RsvgHandle *svg=entry->svg;
    if (!rsvg_handle_has_sub(svg,layer)) return XF_SVG_SKIP;
    rgb&=0xffffff;
    if (entry->rgb!=rgb) {
        char css[96];
        int n=snprintf(css,sizeof css,":root>svg>svg{color:#%06x;overflow:visible!important}",(unsigned)rgb);
        if (!rsvg_handle_set_stylesheet(svg,(const uint8_t *)css,n,NULL)) return XF_SVG_SKIP;
        entry->rgb=rgb;
    }
    /* SVG coordinates start at the text baseline, with y increasing down.
     * Measure and render the same layer, retaining its ancestors' transforms. */
    RsvgRectangle viewport={0,0,2*em,2*em},ink;
    if (!rsvg_handle_get_geometry_for_layer(svg,layer,&viewport,&ink,NULL,NULL) ||
        !(ink.width>0 && ink.height>0)) return XF_SVG_SKIP;
    double scale=size26/(64.0*em);
    ink.x-=em; ink.y-=em;
    double x=floor(ink.x*scale), y=floor(ink.y*scale);
    double right=ceil((ink.x+ink.width)*scale), bottom=ceil((ink.y+ink.height)*scale);
    if (!(x>=-INT_MAX && y>=-INT_MAX && right<=INT_MAX && bottom<=INT_MAX &&
          right>x && bottom>y && right-x<=INT_MAX/4 && bottom-y<=INT_MAX)) return XF_SVG_SKIP;
    int w=(int)(right-x), h=(int)(bottom-y);
    double dx=fmax(-x,right),dy=fmax(-y,bottom);
    /* Bound the centered viewport as well as the actual glyph output. */
    if (dx>2048 || dy>2048 || dx*dy>1048576) return XF_SVG_LIMIT;
    uint8_t *dst=target(user,(int)x,-(int)y,(unsigned)w,(unsigned)h);
    if (!dst) return XF_SVG_SKIP;
    viewport=(RsvgRectangle){0,0,2*dx/scale,2*dy/scale};
    memset(dst,0,(size_t)w*h*4);
    cairo_surface_t *image=cairo_image_surface_create_for_data(dst,CAIRO_FORMAT_ARGB32,w,h,w*4);
    cairo_t *cr=cairo_create(image);
    cairo_translate(cr,-x-dx,-y-dy);
    cairo_scale(cr,scale,scale);
    int ok=cairo_status(cr)==CAIRO_STATUS_SUCCESS &&
           rsvg_handle_render_layer(svg,cr,layer,&viewport,NULL);
    cairo_status_t status=cairo_status(cr);
    cairo_destroy(cr);
    cairo_surface_flush(image);
    if (!status) status=cairo_surface_status(image);
    cairo_surface_destroy(image);
    if (status==CAIRO_STATUS_NO_MEMORY) return XF_SVG_NOMEM;
    if (status || !ok) return XF_SVG_SKIP;
#if G_BYTE_ORDER == G_BIG_ENDIAN
    for (size_t i=0;i<(size_t)w*h;i++) {
        uint8_t *p=dst+4*i;
        uint8_t a=p[0],r=p[1];
        p[0]=p[3]; p[1]=p[2]; p[2]=r; p[3]=a;
    }
#endif
    return XF_SVG_OK;
}

int xf_svg_open(const uint8_t *data, unsigned len, unsigned em, XF_SvgDoc **out) {
    *out=NULL;
    if (!data || len<2 || len>MAX_DOC || !em) return XF_SVG_SKIP;
    uint8_t *unpacked=NULL;
    if (data[0]==0x1f && data[1]==0x8b) {
        int result=expand(data,&len,&unpacked);
        if (result!=XF_SVG_OK) { free(unpacked); return result; }
        data=unpacked;
    }
    /* No base URI. Do not pass nested gzip data to librsvg's decoder. */
    if (data[0]==0x1f && data[1]==0x8b) { free(unpacked); return XF_SVG_SKIP; }
    XF_SvgDoc *doc=calloc(1,sizeof *doc);
    if (!doc) { free(unpacked); return XF_SVG_NOMEM; }
    doc->em=em;
    doc->index=xf_svg_index(data,len);
    if (doc->index) doc->unpacked=unpacked;
    else {
        RsvgHandle *svg=framed(data,len,em);
        free(unpacked);
        if (!svg) { free(doc); return XF_SVG_SKIP; }
        doc->layers[0]=(Layer){.svg=svg,.rgb=UINT32_MAX};
        doc->count=1;
    }
    *out=doc;
    return XF_SVG_OK;
}

void xf_svg_close(XF_SvgDoc *doc) {
    if (!doc) return;
    for (unsigned i=0;i<doc->count;++i) g_object_unref(doc->layers[i].svg);
    xf_svg_index_free(doc->index);
    free(doc->unpacked);
    free(doc);
}
