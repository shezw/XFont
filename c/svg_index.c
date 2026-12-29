/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "svg_index.h"
#include <expat.h>
#include <stdbool.h>
#include <string.h>

/* Many emoji fonts put thousands of independent glyph groups after one
 * <defs>. Index direct children, never rewrite their XML. Documents with
 * styles, nested viewports, or unsupported references take the normal path. */
typedef struct {
    unsigned start, end, first_ref, last_ref;
    bool definition, selected;
} Part;

struct XF_SvgIndex {
    const uint8_t *data;
    unsigned root_end;
    GPtrArray *parts, *refs;
    GHashTable *ids;
};

typedef struct {
    XML_Parser parser;
    GStringChunk *names;
    XF_SvgIndex *index;
    Part *current;
    unsigned depth, length;
    bool in_defs, after_defs;
} Scan;

static void stop(Scan *s) { XML_StopParser(s->parser,XML_FALSE); }

static void XMLCALL doctype(void *user, const char *name, const char *sysid,
                            const char *pubid, int subset) {
    (void)name; (void)sysid; (void)pubid; (void)subset;
    stop(user);
}

static unsigned position(Scan *s, bool end) {
#if XML_MAJOR_VERSION>2 || (XML_MAJOR_VERSION==2 && XML_MINOR_VERSION>=9)
    uint64_t start=XML_GetCurrentByteIndex64(s->parser);
    uint64_t size=end?XML_GetCurrentByteCount64(s->parser):0;
#else
    uint64_t start=XML_GetCurrentByteIndex(s->parser);
    uint64_t size=end?XML_GetCurrentByteCount(s->parser):0;
#endif
    if (start>s->length || size>s->length-start) { stop(s); return 0; }
    return (unsigned)(start+size);
}

static bool attributes(Scan *s, const char **attrs) {
    XF_SvgIndex *i=s->index;
    for (; *attrs; attrs+=2) {
        const char *key=attrs[0], *v=attrs[1];
        if (!strcmp(key,"id")) {
            if (!s->current || !*v || strlen(v)>128 || g_hash_table_size(i->ids)>=65536 ||
                g_hash_table_contains(i->ids,v)) return false;
            g_hash_table_insert(i->ids,g_strdup(v),s->current);
            continue;
        }
        if (!strcmp(key,"style") || !strcmp(key,"class")) return false;
        const char *ref;
        size_t n;
        if (!strcmp(key,"href") || !strcmp(key,"xlink:href")) {
            if (*v!='#') return false;
            ref=v+1; n=strlen(ref);
        } else if (!strncmp(v,"url(#",5)) {
            ref=v+5; n=strlen(ref);
            if (!n || ref[--n]!=')') return false;
        } else {
            if (strchr(v,'(') && strcmp(key,"transform") && strcmp(key,"gradientTransform"))
                return false;
            continue;
        }
        if (!s->current || !n || n>128 || i->refs->len>=262144) return false;
        g_ptr_array_add(i->refs,g_string_chunk_insert_len(s->names,ref,n));
    }
    return true;
}

static void XMLCALL begin(void *user, const char *name, const char **attrs) {
    Scan *s=user;
    XF_SvgIndex *i=s->index;
    if (++s->depth==1) {
        if (strcmp(name,"svg") || !attributes(s,attrs)) { stop(s); return; }
        i->root_end=position(s,true);
        return;
    }
    if (s->depth==2 && !strcmp(name,"defs")) {
        if (i->parts->len || s->after_defs || *attrs) { stop(s); return; }
        s->in_defs=true;
        return;
    }
    if (s->depth>64 || (s->depth==2 && strcmp(name,"g")) ||
        (strcmp(name,"g") && strcmp(name,"path") && strcmp(name,"use") &&
         strcmp(name,"linearGradient") && strcmp(name,"radialGradient") &&
         strcmp(name,"stop") && strcmp(name,"rect"))) {
        stop(s); return;
    }
    if (!s->current) {
        if (i->parts->len>=65536) { stop(s); return; }
        Part *p=s->current=g_new0(Part,1);
        p->start=position(s,false);
        p->first_ref=i->refs->len;
        p->definition=s->in_defs;
        g_ptr_array_add(i->parts,p);
    }
    if (!attributes(s,attrs)) stop(s);
}

static void XMLCALL end(void *user, const char *name) {
    (void)name;
    Scan *s=user;
    if (s->current && s->depth==(s->in_defs?3u:2u)) {
        s->current->end=position(s,true);
        s->current->last_ref=s->index->refs->len;
        if (s->current->end<=s->current->start) stop(s);
        s->current=NULL;
    } else if (s->depth==2 && s->in_defs) {
        s->in_defs=false;
        s->after_defs=true;
    }
    --s->depth;
}

void xf_svg_index_free(XF_SvgIndex *i) {
    if (!i) return;
    g_ptr_array_unref(i->refs);
    g_hash_table_unref(i->ids);
    g_ptr_array_unref(i->parts);
    g_free(i);
}

XF_SvgIndex *xf_svg_index(const uint8_t *data, unsigned len) {
    if (len<65536 || len>G_MAXINT) return NULL;
    /* Avoid indexing large single-glyph images. A missed candidate is safe. */
    const char match[]="id=\"glyph";
    const char *first=g_strstr_len((const char *)data,len,match);
    if (!first) return NULL;
    const char *rest=first+sizeof match-1;
    if (!g_strstr_len(rest,(const char *)data+len-rest,match)) return NULL;
    Scan s={.parser=XML_ParserCreate("UTF-8"),.length=len};
    if (!s.parser) return NULL;
    XF_SvgIndex *i=s.index=g_new0(XF_SvgIndex,1);
    s.names=g_string_chunk_new(8192);
    i->data=data;
    i->parts=g_ptr_array_new_with_free_func(g_free);
    i->ids=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,NULL);
    i->refs=g_ptr_array_new();
    XML_SetUserData(s.parser,&s);
    XML_SetStartDoctypeDeclHandler(s.parser,doctype);
    XML_SetElementHandler(s.parser,begin,end);
    bool ok=XML_Parse(s.parser,(const char *)data,(int)len,XML_TRUE)==XML_STATUS_OK;
    XML_ParserFree(s.parser);
    for (unsigned r=0;ok && r<i->refs->len;r++) {
        gpointer *target=&i->refs->pdata[r];
        *target=g_hash_table_lookup(i->ids,*target);
        if (!*target) ok=false;
    }
    g_string_chunk_free(s.names);
    if (!ok) { xf_svg_index_free(i); return NULL; }
    return i;
}

static gint by_position(gconstpointer a, gconstpointer b) {
    return (int)(*(Part *const *)a)->start-(int)(*(Part *const *)b)->start;
}

GBytes *xf_svg_layer(XF_SvgIndex *i, const char *name) {
    Part *layer=g_hash_table_lookup(i->ids,name);
    if (!layer) return NULL;
    GPtrArray *work=g_ptr_array_new();
    layer->selected=true;
    g_ptr_array_add(work,layer);
    /* Resolve forward and shared references once. Preserve document order
     * when constructing the selected SVG, even for cyclic reference graphs. */
    for (unsigned k=0;k<work->len;k++) {
        Part *p=work->pdata[k];
        for (unsigned r=p->first_ref;r<p->last_ref;r++) {
            Part *dep=i->refs->pdata[r];
            if (dep->selected) continue;
            dep->selected=true;
            g_ptr_array_add(work,dep);
        }
    }
    g_ptr_array_sort(work,by_position);
    GByteArray *out=g_byte_array_sized_new(4096);
    g_byte_array_append(out,i->data,i->root_end);
    bool defs=false;
    for (unsigned k=0;k<work->len;k++) {
        Part *p=work->pdata[k];
        if (p->definition!=defs) {
            defs=p->definition;
            g_byte_array_append(out,(const uint8_t *)(defs?"<defs>":"</defs>"),defs?6:7);
        }
        g_byte_array_append(out,i->data+p->start,p->end-p->start);
        p->selected=false;
    }
    if (defs) g_byte_array_append(out,(const uint8_t *)"</defs>",7);
    g_byte_array_append(out,(const uint8_t *)"</svg>",6);
    g_ptr_array_unref(work);
    return g_byte_array_free_to_bytes(out);
}
