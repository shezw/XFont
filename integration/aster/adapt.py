"""Select XFont in generated copies of Aster text sources. Stop on upstream drift."""
from pathlib import Path
import sys

src, dst = map(Path, sys.argv[1:])
text = src.read_text()

def edit(begin, end, replacement):
    global text
    if text.count(begin) != 1:
        raise SystemExit(f"Unsupported {src.name} anchor {begin!r}")
    i = text.index(begin)
    j = text.index(end, i)
    text = text[:i] + replacement + text[j:]

if src.name == "layout.c":
    edit("    hb_buffer_clear_contents(buffer);",
         "    if (!hb_buffer_allocation_successful(buffer) || t->scope.failed) {",
         """#ifdef ASTER_XFONT_BROWSER
    bool shaped = xfont_run(af->hb, buffer, w->cp+line_start,
        line_end-line_start, run.start-line_start, run.end-run.start,
        (w->levels[run.start]&1) ? HB_DIRECTION_RTL : HB_DIRECTION_LTR,
        w->script[run.start],hb_language_from_string(lang_str,-1),&style->source->ot);
#else
    bool shaped = xf_hb_run32(af->hb, buffer, w->cp+line_start,
        line_end-line_start, run.start-line_start, run.end-run.start,
        (w->levels[run.start]&1) ? HB_DIRECTION_RTL : HB_DIRECTION_LTR,
        w->script[run.start], hb_language_from_string(lang_str,-1));
#endif
#ifdef XFONT_AUDIT
    if (shaped) xf_audit_run(buffer, w->cp+line_start, line_end-line_start);
#endif
""")
    text = text.replace("if (!hb_buffer_allocation_successful(buffer) || t->scope.failed)",
                        "if (!shaped || t->scope.failed)", 1)
    if (src.parent/"xfont_shape.h").exists():
        text = '#include "xfont_shape.h"\n' + text
elif src.name == "raster.c":
    edit("    bool embolden=glyph->bold;", "    if (error) return aster_text_error(t,ASTER_CORRUPT);",
         """#ifdef ASTER_XFONT_COLOR
    FT_Error error = xf_ft_paint_font(face,af->hb,glyph->glyph,raster_size,glyph->bold,0,foreground);
#else
    FT_Error error = xf_ft_render(face,glyph->glyph,raster_size,glyph->bold);
#endif
#ifdef XFONT_AUDIT
    if (!error) xf_audit_glyph(glyph->font, glyph->glyph, raster_size, glyph->bold, face);
#endif
""")
else:
    raise SystemExit("Unexpected source")
text = '''#include "xfont_hb.h"
#ifdef XFONT_AUDIT
#include "audit.h"
#endif
''' + text
if not dst.exists() or dst.read_text() != text:
    dst.write_text(text)
