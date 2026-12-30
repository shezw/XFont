# XFont

[简体中文](README.md) | **English**

XFont is a pure C11 text shaping and glyph rasterization library spanning from heap-free MCU pre-shaped font packs to multi-font dynamic layout, incremental editing, vertical typography, and color glyphs.

XFont produces glyph IDs, UTF-8 source byte ranges, 26.6 fixed-point positions, and on-demand bitmaps (A8 coverage or premultiplied BGRA). It is independent of any graphics backend and pairs directly with rasterizers such as [Roman](https://github.com/shezw/roman). Paragraph bidi reordering, line breaking, and final compositing remain with the host.

## Architecture & Targets

Link only the layer your target platform requires:

| CMake Target | Public Header | Best For | Dependencies & Footprint |
|---|---|---|---|
| `xfont` | [include/xfont.h](include/xfont.h) | Fixed UI labels, numeric gauges, clocks, MCU/Flash devices | Freestanding C11, zero heap, zero external dependencies; Cortex-M4 `-Oz`: 1,228 B `.text`, 64 B max function stack |
| `xfont_sfnt` (or [XFont.cmake](XFont.cmake) `xfont_attach`) | [include/xfont_sfnt.h](include/xfont_sfnt.h) | Pure-C11 SFNT/CFF/WOFF/WOFF2 streaming, OpenType `GDEF`/`GSUB`/`GPOS` shaping, and glyph rasterization with zero FreeType/HarfBuzz | Pure C11 + [Roman](https://github.com/shezw/roman) rasterizer; supports `XFONT_LITE` (MCU nominal pruning) and `XFONT_NO_STDLIB_ALLOC` (custom host allocator audit) |
| `xfont_hb` | [include/xfont_hb.h](include/xfont_hb.h) | Optional reference live shaping via external HarfBuzz/FreeType | HarfBuzz + FreeType (opt-in reference backend, disabled by default) |
| `xfont_browser` | [include/xfont_browser.h](include/xfont_browser.h) | Multi-script fallback, editors, vertical text, variable fonts, color glyphs | `xfont_hb` + ICU 63+; optional COLR v1, OpenType SVG, and system font lookup |
| `xfont-pack` | [tools/pack.c](tools/pack.c) | Build-time packing of known strings and ASCII cells into `.xfp` | Host-only tool running HarfBuzz + FreeType offline with deduplicated A8 masks |

## Features

### 1. Pre-Shaped Font Packs (XFP1)
- `xf_open` validates all offsets and tables once in linear time, supports unaligned Flash/ROM buffers directly, and allocates no heap memory.
- `xf_lookup` performs exact binary search over raw UTF-8 bytes without fabricating missing runs; `xf_glyph` reads placement metrics and borrowed A8 masks.
- `xf_cells` fills a caller-supplied `XF_Glyph` array with independent printable ASCII cells for clocks and counters.

### 2. Multi-Font Dynamic Shaping & Grapheme Fallback
- `XF_FontSet` holds an ordered fallback list; `XF_GlyphRun` is reusable across calls and shares results across measurement, positioning, and lazy rasterization.
- Uses ICU extended grapheme cluster segmentation and script splitting to select per-cluster fonts supporting full forms (combining marks, variation selectors, regional flags, ZWJ emoji sequences), reporting `missing` and `degraded` cluster counts.
- Supports `HB_DIRECTION_LTR`, `RTL`, `TTB`, and `BTT`, explicit language/script tags, sub-range shaping with surrounding line context, and global OpenType features (e.g. `kern=0,liga=0`).

### 3. Carets, Hit Testing & Incremental Editing
- `xf_run_caret` and `xf_run_hit` map between UTF-8 byte offsets and inline 26.6 coordinates; ligatures prefer GDEF caret tables and fall back to even division across graphemes.
- When shaped with `XF_Style.editable = true`, `xf_run_edit` applies UTF-8 byte-range replacements incrementally, reshaping only affected spans and reusing unchanged glyphs. Failed edits leave the previous run intact; `xf_run_trim` releases edit scratch memory.

### 4. Vertical Typography
- `HB_DIRECTION_TTB` and `BTT` support three glyph orientations via `XF_Style.orientation`:
  - `XF_ORIENT_UPRIGHT` (default): native vertical alternates and vertical advances.
  - `XF_ORIENT_MIXED`: per-grapheme classification per Unicode TR50; CJK and upright punctuation stay vertical while Latin/digits are shaped horizontally and rotated 90° clockwise.
  - `XF_ORIENT_SIDEWAYS`: shapes the entire run horizontally and rotates 90° clockwise.
- Placement (`xf_run_at`) and bitmaps (`xf_run_bitmap` / `xf_run_raster`) already include the clockwise turn; `XF_Position.flags & XF_SIDEWAYS` identifies rotated glyphs.

### 5. Font Sources, Variable Fonts & System Fonts
- `XF_Face` supports file paths (`xf_face_path`), borrowed memory (`xf_face_memory`), and custom random-access streams (`xf_face_stream`). One source can back multiple instances with independent pixel sizes, TTC collection indices, and up to 32 variation axes.
- `XF_Limits` enforces caps on raw input bytes, expanded SFNT bytes, and per-source FreeType heap usage (`xf_face_usage` reports current/peak allocations), with SFNT/TTC/WOFF/WOFF2 header screening.
- Enabling `-DXFONT_SYSTEM=ON` exposes explicit host font lookup (`xf_fonts_load_local` / [include/xfont_system.h](include/xfont_system.h)) via CoreText on Apple platforms or Fontconfig elsewhere, matching strictly by full name or PostScript name with no implicit family substitution.

### 6. Color Glyphs
- `xf_run_bitmap` outputs `XF_A8` (grayscale coverage) or `XF_BGRA` (premultiplied BGRA) with palette selection and `0xRRGGBB` foreground color.
- Supports COLR v0/CPAL and bitmap strikes (CBDT/sbix via PNG-enabled FreeType with closest-strike selection and resampling) out of the box.
- Optional `-DXFONT_COLRV1=ON`: renders COLR v1 paint graphs (gradients, transforms, palettes) via HarfBuzz Raster 14.2+.
- Optional `-DXFONT_OTSVG=ON`: builds the isolated `xfont_svg` shared library (librsvg 2.48+, Cairo, Expat, zlib) to stream SFNT `SVG ` tables on demand, render static glyph layers, and index/cache shared documents with bounded memory.

## Repository Layout

```text
.
├── include/            # Public C11 headers (xfont*.h)
├── src/                # C11 implementation sources and private headers
├── cmake/              # Optional CMake modules (OpenTypeSVG.cmake, SystemFonts.cmake)
├── tools/              # Host XFP1 pack generator (pack.c)
├── examples/           # Runnable C11 examples (label / live / browser / specimen / vertical)
├── tests/              # Unit, parity/benchmark, browser, edit, color, and system font tests
├── integration/aster/  # Optional Aster browser engine integration, patches, and test harnesses
├── CMakeLists.txt      # CMake build entry point
└── verify.sh           # End-to-end Release, ASan/UBSan, and Cortex-M4 verification script
```

## Quick Start

### Pre-Shaped Read-Only Pack (Zero Heap)

```c
#include "xfont.h"
#include <assert.h>

void draw_packed(const uint8_t *pack, size_t len) {
    XF_Font font;
    XF_Run run;
    XF_Glyph glyph;
    assert(xf_open(&font, pack, len));
    assert(xf_lookup(&font, "office", 6, &run));
    for (size_t i = 0; i < run.count; ++i) {
        assert(xf_glyph(&run, i, &glyph));
        /* glyph.mask borrows pack directly; A8 format with stride = glyph.width */
    }
}
```

### Single-Face Live Shaping

```c
#include "xfont_hb.h"
#include <assert.h>
#include <string.h>

void draw_live(const char *font_path, const char *text) {
    XF_Live *font = xf_live_open(font_path, 24);
    assert(font != NULL);
    XF_LiveMetrics m;
    assert(xf_live_shape(font, text, strlen(text), "en", &m));
    XF_Glyph glyph;
    for (size_t i = 0; i < m.count; ++i) {
        assert(xf_live_glyph(font, i, &glyph));
        /* Composite or copy glyph.mask before the next call on font */
    }
    xf_live_close(font);
}
```

### Multi-Font Fallback, Editing & Color Bitmaps

```c
#include "xfont_browser.h"
#include <assert.h>

void shape_dynamic(const char *latin, const char *cjk) {
    XF_FontSet *fonts = xf_fonts_create();
    assert(fonts && xf_fonts_add_path(fonts, latin, 32) && xf_fonts_add_path(fonts, cjk, 32));
    XF_GlyphRun *run = xf_run_create();
    assert(run != NULL);

    XF_Style style = {
        .direction = HB_DIRECTION_LTR,
        .language = hb_language_from_string("zh-Hans", -1),
        .editable = true
    };
    const char *text = "office中文";
    assert(xf_run_shape(run, fonts, text, 12, 0, 12, &style));

    XF_Bitmap bmp;
    assert(xf_run_bitmap(run, 5, 0, 0x112233, &bmp));

    XF_EditStats stats;
    assert(xf_run_edit(run, 6, 6, "!", 1, &stats));

    xf_run_destroy(run);
    xf_fonts_destroy(fonts);
}
```

See [examples/label.c](examples/label.c), [examples/live.c](examples/live.c), [examples/browser.c](examples/browser.c), [examples/specimen.c](examples/specimen.c), and [examples/vertical.c](examples/vertical.c) for complete programs.

## Build Options

Requires a C11 compiler and CMake 3.18+.

| CMake Option | Default | Description |
|---|---|---|
| `XFONT_TESTS` | `OFF` | Build dependency-free `xfont-unit-check` and register with `ctest` |
| `XFONT_HARFBUZZ` | `OFF` | Build `xfont_hb` (requires HarfBuzz + FreeType) |
| `XFONT_BROWSER` | `OFF` | Build `xfont_browser` (additionally requires ICU 63+) |
| `XFONT_TOOLS` | `OFF` | Build `xfont-pack`, examples, and integration checks |
| `XFONT_COLRV1` | `OFF` | Enable COLR v1 rendering (requires `XFONT_BROWSER=ON` and `harfbuzz-raster` 14.2+) |
| `XFONT_OTSVG` | `OFF` | Enable `xfont_svg` shared library (requires `librsvg-2.0>=2.48`, Cairo, Expat, zlib) |
| `XFONT_SYSTEM` | `OFF` | Enable explicit host font lookup (`XFONT_SYSTEM_BACKEND=AUTO\|CORETEXT\|FONTCONFIG`) |
| `XFONT_ROMAN` | `../roman` | Path to a Roman checkout with `dist/roman_amalgamation.c` for `xfont-specimen` / `xfont-vertical` |

```sh
# 1. Core XFP1 reader + unit tests (zero external dependencies)
cmake -S . -B build/core -DCMAKE_BUILD_TYPE=MinSizeRel -DXFONT_TESTS=ON
cmake --build build/core
ctest --test-dir build/core --output-on-failure

# 2. Host packer, live shaper, and examples
cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Release -DXFONT_TOOLS=ON
cmake --build build/host
build/host/xfont-pack NotoSans-Regular.ttf 24 examples/labels.txt build/ui.xfp en '0123456789:.'
build/host/xfont-label build/ui.xfp 'office'
build/host/xfont-live NotoSans-Regular.ttf 'office'

# 3. Full dynamic browser shaping library and test suite
cmake -S . -B build/browser -DCMAKE_BUILD_TYPE=Release -DXFONT_BROWSER=ON -DXFONT_TOOLS=ON
cmake --build build/browser
```

## Verification

Run [verify.sh](verify.sh) against a directory containing `NotoSans-Regular.ttf`, `NotoNaskhArabic-Regular.ttf`, `NotoSansDevanagari-Regular.ttf`, and `NotoSansCJKsc-Regular.otf`. It validates Release and ASan/UBSan builds under `-Wall -Wextra -Werror`, multi-script glyph/mask parity, negative input rejection, and Cortex-M4 freestanding cross-compilation:

```sh
# Core + live parity + Cortex-M4
./verify.sh /path/to/fonts

# Full browser suite (requires ICU and fonttools[woff]; optionally set XFONT_TEST_COLRV1 / XFONT_TEST_OTSVG)
./verify.sh /path/to/fonts --browser
```

## Aster Integration

See [integration/aster/README.en.md](integration/aster/README.en.md) for the optional Aster CMake hook, browser shaping/cache/color patches, application font subsetting tools, and desktop/ARMv7 verification workflows.

## License

[BSD-3-Clause](LICENSE). Fonts and third-party dependencies are provided separately under their respective licenses.
