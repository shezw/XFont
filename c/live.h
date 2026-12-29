/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#ifndef XFONT_LIVE_INTERNAL_H
#define XFONT_LIVE_INTERNAL_H
#include "xfont_hb.h"

void *xf_live_open(const char *, uint32_t);
void xf_live_close(void *);
XF_HB *xf_live_hb(void *);

#endif
