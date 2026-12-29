/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#ifndef ASTER_XFONT_OPTIONS_H
#define ASTER_XFONT_OPTIONS_H
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>
#define ASTER_XFONT_BROWSER 1
enum { ASTER_OT_LIMIT = 32 };
typedef struct { uint32_t tag; union { uint32_t value; float coordinate; }; } AsterOTSetting;
typedef struct {
    /* The backing arrays belong to the computed style and live through layout. */
    const AsterOTSetting *features, *axes;
    uint32_t variants;
    uint8_t count, axis_count, kerning, optical;
    float weight, width, slant;
    bool italic;
} AsterOTOptions;
static inline bool aster_ot_active(const AsterOTOptions *o) {
    return o->variants || o->count || o->axis_count || o->kerning || o->optical ||
           o->weight || o->width || o->slant || o->italic;
}
static inline bool aster_ot_same(const AsterOTOptions *a, const AsterOTOptions *b) {
    return a->variants==b->variants && a->kerning==b->kerning && a->optical==b->optical &&
           a->weight==b->weight && a->width==b->width && a->slant==b->slant && a->italic==b->italic &&
           a->count==b->count && a->axis_count==b->axis_count &&
           (!a->count || !memcmp(a->features,b->features,a->count*sizeof(*a->features))) &&
           (!a->axis_count || !memcmp(a->axes,b->axes,a->axis_count*sizeof(*a->axes)));
}
static inline bool aster_ot_valid(const AsterOTOptions *o) {
    if(o->count>ASTER_OT_LIMIT || o->axis_count>ASTER_OT_LIMIT || (o->count && !o->features) ||
       (o->axis_count && !o->axes) || !isfinite(o->weight) || !isfinite(o->width) ||
       !isfinite(o->slant))return false;
    for(unsigned i=0;i<o->axis_count;i++)if(!isfinite(o->axes[i].coordinate))return false;
    return true;
}
/* Two bits per binary choice. Zero retains the font default. */
enum {
    ASTER_OT_COMMON=0, ASTER_OT_DISC=2, ASTER_OT_HIST=4, ASTER_OT_CONTEXT=6,
    ASTER_OT_CAPS=8, ASTER_OT_FIGURE=11, ASTER_OT_SPACING=13, ASTER_OT_FRACTION=15,
    ASTER_OT_ORDINAL=17, ASTER_OT_ZERO=18, ASTER_OT_EAST=19, ASTER_OT_WIDTH=22,
    ASTER_OT_RUBY=24, ASTER_OT_POSITION=25
};
#endif
