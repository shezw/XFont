/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "xfont_browser.h"
#include "xfont_system.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#test); exit(1); } } while (0)

/* Arguments are pairs of PostScript and full names for installed faces. */
int main(int argc,char **argv) {
    CHECK(argc>=3 && argc%2);
    XF_SystemFont file;
    CHECK(xf_system_open(&file,"Foo\0Bar",7)==XF_SOURCE_INVALID && !file.file);
    CHECK(xf_system_open(&file,"XFontUnregisteredName",21)==XF_SOURCE_NOT_FOUND && !file.file);
    XF_GlyphRun *run=xf_run_create();
    CHECK(run);
    for (int i=1;i<argc;i++) {
        const char *name=argv[i],*ps=argv[i-(i%2==0)];
        size_t n=strlen(name);
        XF_SourceStatus status=xf_system_open(&file,name,n);
        printf("%s status=%u index=%u\n",name,(unsigned)status,file.index);
        CHECK(status==XF_SOURCE_OK && file.file);
        FT_Library ft;
        FT_Face face;
        CHECK(!FT_Init_FreeType(&ft));
        unsigned char *data=malloc((size_t)file.bytes);
        CHECK(data && fread(data,1,(size_t)file.bytes,file.file)==file.bytes);
        fclose(file.file);
        CHECK(!FT_New_Memory_Face(ft,data,(FT_Long)file.bytes,file.index,&face));
        CHECK(FT_Get_Postscript_Name(face) && !strcmp(FT_Get_Postscript_Name(face),ps));
        FT_Done_Face(face);
        FT_Done_FreeType(ft);
        free(data);
        XF_FontSet *set=xf_fonts_create();
        XF_Style style={.direction=HB_DIRECTION_LTR};
        CHECK(xf_fonts_load_local(set,name,n,32,(XF_Limits){.input_bytes=file.bytes-1})==XF_SOURCE_LIMIT);
        CHECK(xf_fonts_load_local(set,name,n,32,(XF_Limits){0})==XF_SOURCE_OK);
        CHECK(xf_run_shape(run,set,"Ab",2,0,2,&style));
        XF_Bitmap b;
        CHECK(!xf_run_metrics(run).missing && xf_run_bitmap(run,0,0,0,&b) && b.pixels);
        xf_fonts_destroy(set);
    }
    xf_run_destroy(run);
    return 0;
}
