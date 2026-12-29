/* XFont | X F O N T | 2026-12-29
 * @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com */
#ifndef HB_CUSTOM_MALLOC
#error Include the Aster HarfBuzz config before the XFont paint overrides
#endif
#undef HB_NO_COLOR
#ifdef XF_COLRV1
#undef HB_NO_DRAW
#undef HB_NO_PAINT
#endif
#ifdef XF_OTSVG
#undef HB_NO_SVG
#endif
