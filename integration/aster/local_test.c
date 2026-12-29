/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "view_internal.h"
#include "test_memory.h"
#ifdef XF_TEST_NATIVE
#include "xfont_aster_system.h"
#endif

enum Mode { OFF, DENIED, BAD, LIMIT, FOUND, EXCLUDED, NATIVE };
typedef struct {
    enum Mode mode;
    const char *name;
    uint32_t index;
    unsigned calls, reads, closed;
    uint8_t data[4096];
    size_t size;
} Host;

static AsterStatus host_read(void *ctx,uint64_t offset,void *buf,size_t n,size_t *got) {
    Host *h=ctx;
    CHECK(!h->closed && offset<=h->size && n<=h->size-offset);
    memcpy(buf,h->data+offset,n);
    *got=n;
    ++h->reads;
    return ASTER_OK;
}
static void host_close(void *ctx) {
    Host *h=ctx;
    CHECK(!h->closed);
    ++h->closed;
}
static AsterStatus host_resolve(void *ctx,AsterStringView name,AsterFontStream *s) {
    Host *h=ctx;
    ++h->calls;
#ifdef XF_TEST_NATIVE
    if(h->mode==NATIVE){
        CHECK(strlen(h->name)==name.length && !memcmp(h->name,name.data,name.length));
        AsterStatus status=xf_aster_system_stream(name,s);
        CHECK(status==ASTER_OK && s->face_index==h->index);
        return status;
    }
#endif
    CHECK(name.length==12 && !memcmp(name.data,"Device Icons",12));
    if (h->mode==DENIED) return ASTER_DENIED;
    *s=(AsterFontStream){.context=h,.size=h->mode==BAD?7:h->size,.read=host_read,.close=host_close};
    return ASTER_OK;
}
static AsterNode *sample(AsterDocument *d) {
    for (AsterNode *n=d->nodes;n;n=n->all_next)
        if (aster_node_attribute(n,"id",NULL).length) return n;
    return NULL;
}
static void scenario(Aster *a,Host *h,enum Mode mode) {
    h->mode=mode;
    h->calls=h->reads=h->closed=0;
    size_t live=aster_memory_stats(a).live_bytes;
    AsterDocument *d;
    AsterHTMLParser *parser;
    OK(aster_document_create(a,&d));
    OK(aster_html_parser_create(d,NULL,NULL,&parser));
    char html[768];
    int n=snprintf(html,sizeof html,
        "<!doctype html><style>@font-face{font-family:Example;"
        "src:local('%s'),url('%s');unicode-range:%s}"
        "@font-face{font-family:Unused;src:local('Unused Face')}"
        "span{font-family:Example;display:inline-block;font-size:40px;line-height:40px}"
        "</style><span id=x>home</span>",mode==NATIVE?h->name:"Device Icons",
        mode==NATIVE?"not-installed.ttf":"NotoSans-Regular.ttf",mode==EXCLUDED?"U+E000":"U+0061-007A");
    CHECK(n>0 && (size_t)n<sizeof html);
    OK(aster_html_parser_feed(parser,html,n,true));
    OK(aster_html_parser_destroy(parser));
    AsterViewConfig cfg;
    AsterViewFont font={.path="NotoSans-Regular.ttf"};
    aster_view_config_init(&cfg);
    cfg.backend=ASTER_ROMAN; cfg.width=320; cfg.height=120;
    cfg.fonts=&font; cfg.font_count=1;
    cfg.host_fonts_context=h;
    if (mode!=OFF) cfg.resolve_local_font=host_resolve;
    if (mode==LIMIT) cfg.font_sfnt_bytes=h->size-1;
    AsterView *v;
    OK(aster_view_create(d,&cfg,&v));
    AsterNode *node=sample(d);
    CHECK(node);
    for (int i=0;i<3;i++) {
        AsterRect rect;
        OK(aster_view_node_rect(v,node,&rect));
        if(mode==NATIVE){
            CHECK(aster_text_font_count(v->text)==2 && rect.width>0);
            if(!i)printf("%s collection index %u, home width %.3f px\n",h->name,h->index,rect.width);
        }else CHECK(mode==FOUND?rect.width==40:rect.width>90);
        if (i==0) OK(aster_view_resize(v,360,120));
    }
    CHECK(h->calls==(mode!=OFF && mode!=EXCLUDED));
    CHECK(h->closed==(mode==BAD || mode==LIMIT));
    if (mode==FOUND) CHECK(h->reads);
    OK(aster_document_destroy(d));
    CHECK(h->closed==(mode==FOUND || mode==BAD || mode==LIMIT));
    CHECK(aster_memory_stats(a).live_bytes==live);
}
int main(int argc,char **argv) {
#ifdef XF_TEST_NATIVE
    CHECK(argc==2 || argc==4);
#else
    CHECK(argc==2);
#endif
    char path[4096];
    int len=snprintf(path,sizeof path,"%s/AsterIcons.ttf",argv[1]);
    CHECK(len>0 && (size_t)len<sizeof path);
    Host h={0};
    FILE *file=fopen(path,"rb");
    CHECK(file);
    h.size=fread(h.data,1,sizeof h.data,file);
    CHECK(h.size && feof(file));
    fclose(file);
    TestMemory mem={0};
    Aster *a=test_instance(&mem);
    OK(aster_mount(a,argv[1]));
    for (int i=OFF;i<=EXCLUDED;i++) scenario(a,&h,(enum Mode)i);
#ifdef XF_TEST_NATIVE
    if(argc==4){
        h.name=argv[2];h.index=(uint32_t)strtoul(argv[3],NULL,10);
        scenario(a,&h,NATIVE);
    }
#endif
    OK(aster_destroy(a));
    CHECK(!mem.bytes && !mem.blocks);
    puts("CSS local() opt-in, denied, invalid, limited, loaded, excluded and close ownership passed");
    return 0;
}
