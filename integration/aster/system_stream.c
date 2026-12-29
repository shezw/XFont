/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "xfont_aster_system.h"
#include "xfont_system.h"
#include <limits.h>

static AsterStatus read_at(void *ctx,uint64_t pos,void *dst,size_t n,size_t *got) {
    FILE *fp=ctx;
    *got=0;
    if (pos>LONG_MAX || fseek(fp,(long)pos,SEEK_SET)) return ASTER_IO;
    *got=fread(dst,1,n,fp);
    return *got==n?ASTER_OK:ferror(fp)?ASTER_IO:ASTER_EOF;
}
static void finish(void *ctx) { fclose(ctx); }

AsterStatus xf_aster_system_stream(AsterStringView name,AsterFontStream *out) {
    if (!out) return ASTER_INVALID;
    *out=(AsterFontStream){0};
    XF_SystemFont f;
    XF_SourceStatus status=xf_system_open(&f,name.data,name.length);
    if (status==XF_SOURCE_MEMORY) return ASTER_NOMEM;
    if (status!=XF_SOURCE_OK) return ASTER_NOT_FOUND;
    *out=(AsterFontStream){.context=f.file,.size=f.bytes,.face_index=f.index,
                           .read=read_at,.close=finish};
    return ASTER_OK;
}
