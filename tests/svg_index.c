/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "svg_index.h"
#include "svg_render.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#test); exit(1); } } while (0)

static GString *sample(const char *extra) {
    GString *s=g_string_new("<svg xmlns=\"http://www.w3.org/2000/svg\" "
                            "xmlns:xlink=\"http://www.w3.org/1999/xlink\">"
                            "<defs><g id=\"tile\"><use xlink:href=\"#box\"/></g>"
                            "<rect id=\"box\" y=\"-600\" width=\"600\" height=\"600\"/>"
                            "<linearGradient id=\"solid\"><stop offset=\"0\" stop-color=\"red\"/>"
                            "<stop offset=\"1\" stop-color=\"red\"/></linearGradient>"
                            "<use id=\"A\" xlink:href=\"#B\"/><use id=\"B\" xlink:href=\"#A\"/>"
                            "</defs>");
    g_string_append(s,extra);
    g_string_append(s,"<g id=\"glyph1\"><use fill=\"url(#solid)\" xlink:href=\"#tile\"/></g>");
    g_string_append(s,"<g id=\"glyph2\"><use xlink:href=\"#A\"/></g>");
    for (unsigned i=3;i<26;++i) {
        g_string_append_printf(s,"<g id=\"glyph%u\"><use fill=\"currentColor\" xlink:href=\"#tile\"/>",i);
        for (unsigned j=0;j<(i==25?140:5);++j) g_string_append_printf(s,"%1024s","");
        g_string_append(s,"</g>");
    }
    g_string_append(s,"</svg>");
    return s;
}

static uint8_t *target(void *pixels, int left, int top, unsigned w, unsigned h) {
    CHECK(!left && top==24 && w==24 && h==24);
    return pixels;
}

int main(void) {
    GString *s=sample("");
    const uint8_t *data=(const uint8_t *)s->str;
    XF_SvgIndex *index=xf_svg_index(data,(unsigned)s->len);
    CHECK(index && !xf_svg_layer(index,"glyph42"));
    GBytes *layer=xf_svg_layer(index,"glyph1");
    CHECK(layer);
    gsize size;
    const char *body=g_bytes_get_data(layer,&size);
    CHECK(size<1024 && g_strstr_len(body,size,"id=\"tile\"") &&
          g_strstr_len(body,size,"id=\"box\"") && g_strstr_len(body,size,"id=\"solid\"") &&
          !g_strstr_len(body,size,"glyph2"));
    g_bytes_unref(layer);
    layer=xf_svg_layer(index,"glyph2");
    CHECK(layer);
    body=g_bytes_get_data(layer,&size);
    CHECK(size<1024 && g_strstr_len(body,size,"id=\"A\"") && g_strstr_len(body,size,"id=\"B\""));
    g_bytes_unref(layer);
    xf_svg_index_free(index);

    XF_SvgDoc *doc=NULL;
    CHECK(xf_svg_open(data,(unsigned)s->len,1000,&doc)==XF_SVG_OK);
    uint8_t dst[24*24*4];
    for (unsigned pass=0;pass<2;pass++) {
        for (unsigned i=1;i<=25;++i) {
            if (i==2) continue;
            uint32_t color=i==1?0xff0000:pass?0x112233:0x335599;
            CHECK(xf_svg_render(doc,i,40*64,i==1?0:color,target,dst)==XF_SVG_OK);
            for (size_t p=0;p<sizeof dst;p+=4)
                CHECK(dst[p]==(color&255) && dst[p+1]==((color>>8)&255) &&
                      dst[p+2]==(color>>16) && dst[p+3]==255);
        }
    }
    CHECK(xf_svg_render(doc,98,40*64,0,target,dst)==XF_SVG_SKIP);
    xf_svg_close(doc);
    g_string_free(s,TRUE);
    const char *fallback[]={"<style>rect{color:blue}</style>","<g id=\"tile\"/>",
                            "<g><use xlink:href=\"#missing\"/></g>","<g style=\"fill:red\"/>"};
    for (unsigned i=0;i<G_N_ELEMENTS(fallback);i++) {
        s=sample(fallback[i]);
        CHECK(!xf_svg_index((const uint8_t *)s->str,(unsigned)s->len));
        g_string_free(s,TRUE);
    }
    puts("SVG index references, cycles, eviction, oversized layer and document fallback OK");
    return 0;
}
