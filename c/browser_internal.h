/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#ifndef XFONT_BROWSER_INTERNAL_H
#define XFONT_BROWSER_INTERNAL_H
#include "xfont_browser.h"

typedef struct {
    XF_HB *hb;
    struct XF_Instance *owner;
} XF_Entry;
void xf_instance_close(struct XF_Instance *);
bool xf_instance_begin(XF_Entry *);
bool xf_instance_ok(XF_Entry *);

struct XF_FontSet {
    XF_Entry *faces;
    size_t count, capacity;
};

typedef struct {
    uint32_t byte, face;
    hb_script_t script;
    uint32_t flags;
    int64_t caret;
} XF_Cluster;

static inline bool xf_same_span(XF_Cluster a, XF_Cluster b) {
    return a.face==b.face && a.script==b.script && !((a.flags^b.flags)&XF_SIDEWAYS);
}

struct XF_GlyphRun {
    XF_FontSet *fonts;
    XF_Position *positions;
    XF_Cluster *cells; /* logical order, followed by a sentinel */
    size_t capacity, cell_capacity, cells_used;
    XF_Metrics metrics;
    struct XF_Edit *edit;
    bool ready;
};

bool xf_browser_record(XF_GlyphRun *,const char *,size_t,const XF_Style *);
void xf_browser_forget(XF_GlyphRun *);
enum { XF_CONTEXT_BYTES=32 };
typedef struct {
    const XF_GlyphRun *old;
    size_t prefix,suffix,left_cells,right_cells;
    XF_EditStats stats;
} XF_Change;
bool xf_browser_prepare(XF_GlyphRun *,XF_FontSet *,const char *,int32_t,int32_t,int32_t,
                        const XF_Style *,XF_Change *);
bool xf_browser_segments(XF_GlyphRun *,const char *,int32_t,const XF_Style *,XF_Change *);
bool xf_browser_reuse(XF_GlyphRun *,int32_t,size_t,size_t,const XF_Style *,XF_Change *);
bool xf_browser_span(XF_GlyphRun *,const char *,int32_t,size_t,size_t,const XF_Style *);
bool xf_browser_place(XF_GlyphRun *,const char *,int32_t,size_t,size_t,const XF_Style *,size_t);
bool xf_browser_reserve(XF_GlyphRun *,size_t);

#endif
