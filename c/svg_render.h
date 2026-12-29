/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#ifndef XFONT_SVG_RENDER_H
#define XFONT_SVG_RENDER_H
#include <stdint.h>

/* The target approves the bounds before allocating. Its borrowed output
 * is top-down premultiplied BGRA with exactly 4 * width bytes per row. */
typedef uint8_t *(*XF_SvgTarget)(void *, int left, int top, unsigned width, unsigned height);
enum { XF_SVG_MAX_DOC=16*1024*1024 };
enum { XF_SVG_SKIP, XF_SVG_OK, XF_SVG_NOMEM, XF_SVG_LIMIT };
typedef struct XF_SvgDoc XF_SvgDoc;
/* The document may borrow uncompressed XML until xf_svg_close(). */
int xf_svg_open(const uint8_t *bytes, unsigned length, unsigned em, XF_SvgDoc **out);
int xf_svg_render(XF_SvgDoc *doc, uint32_t id, int32_t size26, uint32_t rgb,
                  XF_SvgTarget target, void *user);
void xf_svg_close(XF_SvgDoc *doc);
#endif
