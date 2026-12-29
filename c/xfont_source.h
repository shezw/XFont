/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#ifndef XFONT_SOURCE_H
#define XFONT_SOURCE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Header screening and budgets. The decoder still validates the tables.
 * A zero limit means the host supplies its own limit. */
typedef enum {
    XF_SOURCE_OK, XF_SOURCE_INVALID, XF_SOURCE_LIMIT, XF_SOURCE_IO,
    XF_SOURCE_UNSUPPORTED, XF_SOURCE_MEMORY, XF_SOURCE_NOT_FOUND
} XF_SourceStatus;
typedef enum { XF_SFNT, XF_COLLECTION, XF_WOFF, XF_WOFF2 } XF_Container;
typedef struct {
    XF_Container container;
    uint32_t face_count;
    uint64_t sfnt_bytes;
} XF_SourceInfo;

/* Supply min(48,input_size) bytes at the start of the source. */
XF_SourceStatus xf_font_header(const void *header, size_t available, uint64_t input_size,
                               uint64_t max_sfnt_bytes, XF_SourceInfo *out);
#ifdef __cplusplus
}
#endif
#endif
