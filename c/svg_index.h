/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#ifndef XFONT_SVG_INDEX_H
#define XFONT_SVG_INDEX_H
#include <glib.h>
#include <stdint.h>

/* The index borrows UTF-8 XML. A NULL index requests full-document parsing. */
typedef struct XF_SvgIndex XF_SvgIndex;
XF_SvgIndex *xf_svg_index(const uint8_t *data, unsigned len);
GBytes *xf_svg_layer(XF_SvgIndex *index, const char *name);
void xf_svg_index_free(XF_SvgIndex *index);
#endif
