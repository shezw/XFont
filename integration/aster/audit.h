// Test-only tracing. No tracing, logging or file I/O in the production adapter.
#include <stdio.h>
static inline void xf_audit_run(hb_buffer_t *b, const uint32_t *line, size_t length) {
    unsigned count, missing=0;
    const hb_glyph_info_t *info=hb_buffer_get_glyph_infos(b,&count);
    for (unsigned i=0; i<count; ++i) {
        if (!info[i].codepoint) {
            ++missing;
            if (info[i].cluster < length)
                fprintf(stderr,"xf-missing U+%04X\n",line[info[i].cluster]);
        }
    }
    fprintf(stderr,"xf-run %u %u\n",count,missing);
}
static inline void xf_audit_glyph(unsigned font, unsigned id, int size, bool bold, FT_Face face) {
    fprintf(stderr,"xf-glyph %u %u %d %d %u %u\n", font,id,size,bold,
            face->glyph->bitmap.width,face->glyph->bitmap.rows);
}
