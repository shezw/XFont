/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "view_internal.h"
#include "aster/script.h"
#include "test_memory.h"

typedef struct {
    TestMemory memory;
    unsigned refusals, remaining;
} Host;

/* The deliberately odd buffer size identifies an allocation after the
 * script increments its counter, independent of compiler table sizes. */
static void *allocate(void *context,size_t bytes)
{
    Host *host=context;
    if (host->remaining && bytes==65539+sizeof(AsterAllocation)) {
        ++host->refusals;
        --host->remaining;
        return NULL;
    }
    return test_allocate(&host->memory,bytes);
}

static AsterStatus evaluate(AsterScript *script,const char *source)
{
    return aster_script_evaluate(script,source,strlen(source),"draw.js",false);
}

static void check(const char *app,unsigned refusals,bool throws,bool cap)
{
    Host host={0};
    AsterConfig config;
    aster_config_init(&config);
    config.platform=aster_posix_platform();
    config.platform.context=&host;
    config.platform.allocate=allocate;
    config.platform.deallocate=test_free;
    Aster *a;
    OK(aster_create(&config,&a));
    OK(aster_mount(a,app));
    size_t baseline=aster_memory_stats(a).live_bytes;
    AsterDocument *document;
    OK(aster_document_create(a,&document));
    AsterScript *script;
    AsterScriptConfig sc={.stack_limit=4*1024*1024};
    OK(aster_script_create(document,&sc,&script));
    AsterViewConfig vc;
    aster_view_config_init(&vc);
    AsterViewFont font={.path="NotoSans-Regular.ttf",.family="Test"};
    vc.fonts=&font;
    vc.font_count=1;
    vc.width=128;
    vc.height=96;
    vc.backend=ASTER_CAIRO;
    AsterView *view;
    OK(aster_view_create(document,&vc,&view));
    const char html[]="<!doctype html><canvas id=c width=64 height=64></canvas>";
    AsterHTMLParser *parser;
    OK(aster_html_parser_create(document,NULL,NULL,&parser));
    OK(aster_html_parser_feed(parser,html,sizeof(html)-1,true));
    OK(aster_html_parser_destroy(parser));

    const char *init="var calls=0,ctx=document.getElementById('c').getContext('2d');";
    const char *draw="draw(false)";
    const char *fail="draw(true)";
    const char *define="function draw(fail){calls++;new ArrayBuffer(65539);ctx.font='16px Test';"
                       "if(fail)throw Error('ordinary exception');ctx.fillText('ABC',1,22)}";
    const char *once="if(calls!==1)throw Error('incorrect execution count');";
    OK(evaluate(script,init));
    OK(evaluate(script,define));
    size_t limit=a->memory.limit_bytes;
    if (cap) a->memory.limit_bytes=a->memory.live_bytes+a->memory.reserved_bytes+8192;
    uint64_t failures=a->memory.allocation_failures;
    host.remaining=refusals;
    AsterStatus result=evaluate(script,throws?fail:draw);
    host.remaining=0;
    CHECK(a->memory.live_bytes+a->memory.reserved_bytes<=a->memory.limit_bytes);
    a->memory.limit_bytes=limit;
    CHECK(host.refusals==(cap?0:refusals>1?2:refusals));
    if (cap || refusals>1) {
        CHECK(result==ASTER_NOMEM && a->memory.allocation_failures>failures);
        CHECK(evaluate(script,once)==ASTER_NOMEM);
        CHECK(aster_script_checkpoint(script)==ASTER_NOMEM);
        CHECK(aster_script_dispatch_event(script,NULL,"load",false,false,NULL)==ASTER_NOMEM);
        aster_script_collect(script);
    } else {
        CHECK(result==(throws?ASTER_INVALID:ASTER_OK));
        CHECK(a->memory.allocation_failures==failures);
        OK(evaluate(script,once));
    }

    OK(aster_script_destroy(script));
    OK(aster_script_create(document,&sc,&script));
    OK(evaluate(script,init));
    OK(evaluate(script,define));
    OK(evaluate(script,draw));
    OK(evaluate(script,once));
    OK(aster_script_destroy(script));
    OK(aster_document_destroy(document));
    CHECK(aster_memory_stats(a).live_bytes==baseline);
    OK(aster_destroy(a));
    CHECK(!host.memory.bytes && !host.memory.blocks);
}

int main(int argc,char **argv)
{
    (void)test_instance;
    CHECK(argc==2);
    check(argv[1],0,false,false);
    check(argv[1],1,false,false);
    check(argv[1],1,true,false);
    check(argv[1],2,false,false);
    check(argv[1],1000,false,false);
    check(argv[1],1000,false,true);
    puts("PASS XJS one-shot allocation retry, ordinary throw, hard cap, fatal OOM and same-document restart");
    return 0;
}
