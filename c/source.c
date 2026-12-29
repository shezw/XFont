/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#include "xfont_source.h"

static uint16_t read16(const uint8_t *p) {
    return (uint16_t)((unsigned)p[0]<<8 | p[1]);
}
static uint32_t read32(const uint8_t *p) {
    return ((uint32_t)read16(p)<<16) | read16(p+2);
}
static int sfnt(uint32_t value) {
    return value==0x00010000 || value==0x4f54544f || value==0x74727565 ||
           value==0x74797031; /* TrueType, OTTO, true, typ1 */
}

XF_SourceStatus xf_font_header(const void *header, size_t available, uint64_t n,
                               uint64_t max_sfnt, XF_SourceInfo *out) {
    if (!out) return XF_SOURCE_INVALID;
    *out=(XF_SourceInfo){0};
    if (!header || available<12 || n<available) return XF_SOURCE_INVALID;
    const uint8_t *p=header;
    uint32_t magic=read32(p);
    XF_SourceInfo h={XF_SFNT,1,n};
    if (sfnt(magic)) {
        unsigned tables=read16(p+4);
        if (!tables || 12+16*tables>n) return XF_SOURCE_INVALID;
    } else if (magic==0x74746366) {
        h.container=XF_COLLECTION;
        h.face_count=read32(p+8);
        if (!h.face_count || h.face_count>(n-12)/4) return XF_SOURCE_INVALID;
    } else if (magic==0x774f4646 || magic==0x774f4632) {
        h.container=magic==0x774f4646?XF_WOFF:XF_WOFF2;
        size_t bytes=h.container==XF_WOFF?44:48;
        if (available<bytes || read32(p+8)!=n) return XF_SOURCE_INVALID;
        uint32_t flavor=read32(p+4);
        if (flavor==0x74746366 && h.container==XF_WOFF2)
            h.face_count=0; /* collection size is known only after decoding */
        else if (!sfnt(flavor)) return XF_SOURCE_UNSUPPORTED;
        unsigned tables=read16(p+12);
        if (!tables || read16(p+14)) return XF_SOURCE_INVALID;
        h.sfnt_bytes=read32(p+16);
        if (h.sfnt_bytes<12+16*tables) return XF_SOURCE_INVALID;
        if (h.container==XF_WOFF && n-44<20*tables) return XF_SOURCE_INVALID;
        if (h.container==XF_WOFF2 && (!read32(p+20) || read32(p+20)>n-48))
            return XF_SOURCE_INVALID;
    } else return XF_SOURCE_UNSUPPORTED;
    if (max_sfnt && h.sfnt_bytes>max_sfnt) return XF_SOURCE_LIMIT;
    *out=h;
    return XF_SOURCE_OK;
}
