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

struct XF_GlyphRun {
    XF_FontSet *fonts;
    XF_Position *positions;
    XF_Cluster *cells; /* logical order, followed by a sentinel */
    size_t capacity, cell_capacity, cells_used;
    XF_Metrics metrics;
    bool ready;
};

#endif
