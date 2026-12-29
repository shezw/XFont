/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
/* XFont reads the SVG directory through FT_Load_Sfnt_Table. Keeping
 * FreeType's second, eager SVG loader would pin the entire table even
 * for a one-glyph request on an Aster stream. */
#include <freetype/config/ftoption.h>
#undef FT_CONFIG_OPTION_SVG
