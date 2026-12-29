/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#ifndef XFONT_SYSTEM_H
#define XFONT_SYSTEM_H
#include "xfont_source.h"
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Host-only lookup by full or PostScript name. No family substitution.
 * On success the caller owns the file and closes it exactly once. */
typedef struct { FILE *file; uint64_t bytes; uint32_t index; } XF_SystemFont;
XF_SourceStatus xf_system_open(XF_SystemFont *, const char *name, size_t bytes);

#ifdef __cplusplus
}
#endif
#endif
