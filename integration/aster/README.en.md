# XFont in Aster

[简体中文](README.md) | **English**

The [integration script](XFont.cmake) reuses Aster's font objects, allocator, font fallback, ICU bidi layout, and caches. XFont's [live backend](../../src/xfont_hb.c) takes a full line of UTF-32 context plus the target range to shape, preserving script, language, direction, BOT/EOT flags, and codepoint-indexed clusters. FreeType rasterizes at Aster's requested 26.6 pixel size and synthetic bold flag, while compositing stays on Aster's selected graphics backend. This path links Aster's bundled HarfBuzz and FreeType for dynamic text.

CMake generates adapted copies of `layout.c` and `raster.c` inside the build directory without modifying upstream files. The adapter targets specific Aster internals and aborts configuration on unrecognized source layouts. Devices using only pre-shaped assets can link the standalone [pure C11 reader](../../src/xfont.c) independently.

## Browser Integration

Hosts replacing only shaping and rasterization can point directly to an unmodified Aster tree. To enable web CSS font controls, form language propagation, and cache integration, first prepare an isolated patched source tree under XFont. The script requires a fresh destination directory, applies patches in order, stops on any mismatch, and never mutates the original Aster checkout.

```sh
python3 integration/aster/prepare.py "$ASTER" build/aster-browser
export ASTER="$PWD/build/aster-browser"
```

The browser patch passes `font-kerning`, `font-feature-settings`, and `font-variant-ligatures/caps/numeric/east-asian/position` longhands into a single HarfBuzz shaping call. Each explicit list allows up to 32 entries, with later explicit tags overriding higher-level shorthands and earlier duplicates. Nodes without these properties allocate no extra option tables. Layout caches compare feature settings, while short-run and intrinsic-width caches bypass non-default settings. Inputs, placeholders, textareas, selects, and image alt text inherit node language. The patches target Aster around `fe9dab9` under its [BSD-3-Clause](patches/LICENSE) license, retaining original copyright notices.

### Variable Fonts

Following the [CSS Fonts `font` shorthand](https://www.w3.org/TR/css-fonts-4/#font-prop), declarations such as `font: italic small-caps 600 condensed 40px/72px VF` set small-caps (`smcp`) and stretch keywords, while percentage widths use the `font-stretch` / `font-width` longhand. The patch handles both CSSOM and Canvas shorthands (Canvas ignores line-height). In the synthetic 3-axis test font, four `e` glyphs at 40 px measure 48, 80, and 120 px for condensed, normal, and expanded widths.

The inherited property [`font-synthesis-weight: none`](https://www.w3.org/TR/css-fonts-4/#font-synthesis-weight) disables synthetic emboldening without being reset by `font` and while still allowing the font's `wght` axis.

When present on the selected face, `font-weight`, `font-stretch`, italic/oblique styles, and [CSS Fonts 4 optical sizing](https://www.w3.org/TR/css-fonts-4/#font-optical-sizing-def) (`auto` uses CSS size; `none` keeps defaults) populate axis coordinates before applying `font-variation-settings` (last duplicate wins, clamped to font bounds). Coordinates apply before `ch` and `ex` metrics and are keyed across shaping, redraws, and bitmap reuse.

After generating synthetic fonts with `tests/make_fonts.py`, pass `--fixtures build/fixtures` to `browser.py` to test explicit axes, high-level properties, alternating inline weights, and `2ch` layout (and optionally `--variable-cjk /path/to/NotoSansCJKsc-VF.ttf`). Across the 28-scene comparison against the short-run cache baseline, instance heap peaks increase by 674 to 1,554 B with identical shaping counts, bitmap loads, and pixels. Pass `--roman-object /path/to/roman.c.o` to both `drivers.py` runs to pin Roman when comparing across trees.

### Dynamic Text & Per-Cluster Fallback

When primary app fonts are subsetted, runtime inputs (addresses, contacts, etc.) still need fallback fonts listed in `font-family` order (e.g., `font-family: AppSubset, RegionalFallback`). Unlisted fonts are not auto-bundled; Aster's host-registered fonts also participate in fallback and must be accounted for when testing missing glyphs.

Single codepoints keep the existing cmap cache. Multi-codepoint graphemes are probed via HarfBuzz for both web font requests and final shaping, preferring full matches, base-preserving forms, then highest coverage across combining accents, UVS, regional flags, and common ZWJ emoji sequences. Unmatched clusters preserve `.notdef` for diagnostics. Probes inspect individual clusters while final shaping merges contiguous same-face runs with full-line context.

### Color Text

Browser integration enables `XFONT_COLOR` by default, reusing Aster's PNG decoder for CBDT bitmaps (external FreeType builds provide their own color/PNG support). COLR v0 uses palette 0 by default, and foreground-colored layers are cached per CSS text color. Premultiplied BGRA pixels account for 4 bytes per pixel with opacity applied at compositing time. Single-channel GPU glyph atlases return `ASTER_UNSUPPORTED` for color or variable glyphs; verification covers Roman's CPU path.

`browser.py --fixtures build/fixtures` checks 20, 40, and 60 px full frames for layered and bitmap color fonts, semi-transparent blending, and alternating foreground colors. For grayscale-only builds, configure `-DXFONT_COLOR=OFF` and pass `--no-color`.

Enabling `-DXFONT_COLRV1=ON` (with `XFONT_COLOR=ON`) compiles Aster's bundled HarfBuzz Raster using the existing allocator. Pass `--fixtures build/fixtures --colrv1` to `browser.py` to test gradients, translation bounds, and color caching. Disabled by default; on macOS arm64 Release XJS host objects, enabling COLR v1 adds 180,224 B to `__TEXT` (binary 9,000,824 B → 9,274,072 B).

Desktop hosts can also enable `-DXFONT_OTSVG=ON` (with `XFONT_COLOR=ON`; see [SVG notes](../../README.en.md#6-color-glyphs)). This path uses system librsvg, Cairo, and GLib outside the Aster instance heap, so process RSS should be tracked separately. Pass `--fixtures build/fixtures --otsvg` to `browser.py` to verify 20, 40, and 60 px SVG frames match COLR v0 and CBDT references and check foreground recoloring.

To test real fonts from [Google Fonts color-fonts](https://github.com/googlefonts/color-fonts/tree/main/fonts), run `python3 integration/aster/svg.py build/web/xf-drivers/xfont /path/to/color-fonts/fonts build/svg-frames`, which renders eight 72 px emoji onto a 788 × 124 Roman surface, verifies color pixels per cell, compares 8 MiB vs unlimited raw frames, and checks cleanup.

On macOS arm64 XJS traced builds with bundled FreeType, both budget tiers match the `540abf1` unlimited reference pixels (offline 8 MiB run below; external canvas adds 390,848 B):

| Font | Instance Heap Peak | Process Peak RSS |
|---|---:|---:|
| `noto-picosvgz.ttf` | 4,183,551 B | 46,366,720 B |
| `noto-untouchedsvgz.ttf` | 2,655,826 B | 40,566,784 B |

### Cache Budgets

The short-run cache stores up to 32 bytes of UTF-8 input, matching exact text, face identity, pixel size, script, and language for standalone full-line LTR runs without carets, bounds, variation axes, or explicit OpenType features. Lookups probe up to 4 neighboring slots with LRU eviction.

Each slot occupies 232 B on arm64, storing up to 32 glyphs without offsets or 16 glyphs with x/y offsets. Runs whose glyph IDs, 26.6 advances, or offsets do not fit losslessly in 16 bits shape normally without caching. [cache_test.c](cache_test.c) checks caret-enabled shaping, cold/warm hits, combining marks, the 16/17-glyph boundary, and 1,024 px glyphs.

`aster_text_cache_limit` sets independent budgets for bitmaps, layouts, and font streams (evicting bitmaps/layouts LRU while keeping held layouts valid; reallocating stream pages cleanly with `ASTER_NOMEM` fallback to direct reads). `aster_text_cache_usage` reports live usage. Short-run slots are fixed per instance.

Across 28 traced scenes on identical XJS, Roman, and subset fonts ([cache.csv](cache.csv)), primary shaping calls drop from 2,706 to 1,934 (−28.5%, excluding cluster fallback probes). `-DXFONT_SHAPE_CACHE_SLOTS=64` sets the slot count (power of two ≥ 4; [slots.csv](slots.csv)):

| Slots | Fixed Space / Instance | 28-Scene Shaping Calls |
|---:|---:|---:|
| 4 | 928 B | 2,958 |
| 8 | 1,856 B | 2,676 |
| 16 | 3,712 B | 2,360 |
| 32 | 7,424 B | 2,073 |
| 64 (default) | 14,848 B | 1,934 |
| 128 | 29,696 B | 1,922 |

```sh
cmake --build build/web --target xfont-cache-check
build/web/xfont-cache-check build/web/runtime/text-fixtures/app
# Compare two directories produced by identical samples.py --compact runs.
python3 integration/aster/cache_compare.py build/before build/after
```

### Web `local()` Host Font Access

`AsterViewConfig.resolve_local_font` is `NULL` by default. Hosts opt in with `(host_fonts_context, name, AsterFontStream*)`, matching strictly by [full font name or PostScript name](https://www.w3.org/TR/css-fonts-4/#src-desc) (never treating web input as a filesystem path). Child frames do not inherit the callback by default.

Returning `ASTER_OK` transfers stream close ownership to Aster; non-OK returns leave cleanup to the host and continue fallback through remaining `@font-face` sources. Fonts open lazily and respect `unicode-range`. Verify with `xfont-local-check build/web/runtime/text-fixtures/app`.

Hosts wanting system font lookup can enable `-DXFONT_SYSTEM=ON`, link `xfont_aster_system`, validate allowed names in their callback, and delegate to [xf_aster_system_stream](xfont_aster_system.h). For large TTC collections, `font_sfnt_bytes` covers the entire collection file. Test installed fonts via `xfont-local-check build/web/runtime/text-fixtures/app "Menlo Bold" 1`.

### Web Font Memory

In-memory WOFF and WOFF2 buffers are borrowed only during registration: once FreeType produces an SFNT stream, Aster drops the compressed input immediately. Plain TTF/OTF memory registrations keep owned copies, while file paths and host streams page-read on demand.

`AsterViewConfig.font_download_bytes` bounds transfer size and `font_sfnt_bytes` bounds expanded font size (64 MiB default; per-registration override via `AsterFontOptions.max_sfnt_bytes`). Oversized inputs return `ASTER_DENIED` so CSS falls through to the next source. Container header screening complements rather than replaces untrusted font isolation; decompression scratch still uses instance memory.

Measured on macOS arm64 with Aster FreeType 2.15 using [source_test.c](source_test.c) on Noto Sans (heap delta during registration, excluding caller input and first rasterization; fontTools 4.68.0, Brotli 1.2.1):

| WOFF2 Encoding | File Bytes | Upstream Open Peak | XFont Open Peak | Upstream Resident | XFont Resident |
|---|---:|---:|---:|---:|---:|
| Default | 194,236 | 2,403,651 | 2,015,330 | 774,906 | 580,630 |
| Brotli quality 7 | 214,612 | 2,272,496 | 1,843,420 | 795,282 | 580,630 |

```sh
python3 tests/make_fonts.py build/fixtures --latin build/web/runtime/text-fixtures/app/NotoSans-Regular.ttf
cmake --build build/web --target xfont-source-check
build/web/xfont-source-check build/fixtures/latin.woff2
```

### Lazy Loading & Reflow

The browser patch keeps `document.fonts.ready` Promises and callbacks alive on XJS hosts while waiting on network font loads, releasing references on completion, replacement, or teardown (QuickJS native paths need no extra ref). Once loaded, Aster triggers reflow and XFont invalidates its shaping cache.

With Cairo, networking, and WOFF2 enabled (`aster_view_demo`, `aster_text_fixtures`, Python + Pillow), run loopback-only tests:

```sh
python3 integration/aster/loading.py "$ASTER" build/web --output build/loading
```

All five paths (TTF, pre-load layout query, two WOFF2 cases, dynamic registration + Canvas + failed-load `ready` settlement) pass on both XJS and QuickJS on macOS arm64 (`home` width transitions from 130.671875 px to 48 px, matching the original TTF frame pixel-for-pixel).

The [select-control regression patch](patches/font-display.patch) verifies hidden vs loaded labels across both directory and ASTP mounts (`ctest --test-dir build/web -R '^aster_font_display_cairo_' --output-on-failure`), including 584/582 fault-injection points and 100 pending-teardown cycles.

## Building & Testing

Run from the XFont root with Aster dependencies, matching `libxjs.a`, Python 3, `hb-subset`, and `hb-shape` (plus optional FFmpeg for PNG export). Set absolute paths for `ASTER`, `XJS`, `ROMAN`, and `SAMPLES`:

```sh
cmake -S "$ASTER" -B build/web -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release \
  -DASTER_PROFILE=DESKTOP_FULL -DASTER_HEADLESS_ONLY=ON -DASTER_BUILD_PLAYGROUNDS=OFF \
  -DASTER_JS_ENGINE=XJS -DASTER_XJS_ROOT="$XJS" -DMCU_OPTIMIZE=OFF \
  -DASTER_BACKEND_ROMAN=ON -DASTER_ROMAN_ROOT="$ROMAN" \
  -DASTER_BACKEND_CAIRO=OFF -DASTER_BACKEND_THORVG=OFF -DASTER_BACKEND_GPU=OFF \
  -DSVG_ENABLE=ON -DWEBP_ENABLE=ON -DNET_ENABLE=ON -DHTTP_ENABLE=ON -DTLS_ENABLE=ON \
  -DASTER_PBT_JIT_ENABLE=OFF -DASTER_INSPECTOR_ENABLE=OFF \
  -DCMAKE_PROJECT_Aster_INCLUDE="$PWD/integration/aster/XFont.cmake" -DXFONT_AUDIT=ON
cmake --build build/web --target aster_view_demo aster_text_fixtures -j 8
python3 integration/aster/drivers.py "$ASTER" build/web
python3 integration/aster/test_assets.py
python3 integration/aster/test_budget.py
# Additional checks when using the patched browser tree (requires fontTools):
python3 tests/make_fonts.py build/fixtures
python3 integration/aster/browser.py build/web/xf-drivers/xfont build/web/runtime/text-fixtures/app \
  --fixtures build/fixtures
python3 integration/aster/samples.py --apps "$SAMPLES/apps" \
  --control build/web/xf-drivers/control --xfont build/web/xf-drivers/xfont \
  --fonts build/web/runtime/text-fixtures/app --out build/release --compact
```

Disable `XFONT_AUDIT` for production builds. Test drivers step both engines with fixed 50 ms ticks to prevent animation drift; click replays capture frame 12 and require fresh shaping after navigation.

## Application Font Subsetting

`--compact` writes runnable app copies under `<out>/apps/`. You can also package a single app directly:

```sh
python3 integration/aster/assets.py "$SAMPLES/apps/coffee-machine/dist/react" \
  build/coffee --fonts build/web/runtime/text-fixtures/app --compact --symbols '−'
build/web/runtime/aster_view_demo --app "$PWD/build/coffee" --backend roman \
  --viewport 1280x720 --budget-mib unlimited --headless --frames 1 --dump build/coffee.argb
```

[assets.py](assets.py) collects codepoints from source files, text assets, common escapes, and HTML entities while retaining basic ASCII, OpenType layout features, and font name records. Only `NotoSans-Regular.ttf` and `NotoSansCJKsc-Regular.otf` in the app root are subsetted; other fonts and assets stay untouched. Pass `--extra strings.txt` (repeatable) for dynamic known strings; open-vocabulary apps should keep full fonts or declare fallbacks. Missing glyphs in upstream sample fonts (U+2212 in coffee-machine, U+2190/U+2192 in effects-showcase) are supplemented identically on both baseline and subset sides while preserving licenses.

## Measured Coverage

[results.csv](results.csv) covers 28 pages across `coffee-machine` (React/Vue), `chinese-kiosk` (React/Vue), `music-player` (React/Vue/HD), and `effects-showcase` (Aster `fe9dab9`, Roman `cd5c7b0`, XJS `d70c3d2`, sampleApps `613af97`). All 28 ARGB frames match byte-for-byte across 1,934 shaping calls and 6,689 glyph rasterizations with 0 `.notdef` misses. Full breakdowns are in [sizes.csv](sizes.csv) and [heap.csv](heap.csv):

| App | Full Fonts | Subset Fonts | Asset Reduction | First-Frame Heap Peak Drop |
|---|---:|---:|---:|---:|
| Chinese Kiosk React | 17,184,960 B | 555,584 B | 96.8% | 1,008 KiB |
| Chinese Kiosk Vue | 17,184,960 B | 551,084 B | 96.8% | 1,009 KiB |
| Coffee Machine React | 714,396 B | 189,584 B | 73.5% | 103 KiB |
| Coffee Machine Vue | 714,396 B | 186,512 B | 73.9% | 105 KiB |

### Same-Font Release Comparison

Measuring pure integration overhead with identical subset apps (`XFONT_AUDIT=OFF`, `XFONT_SYSTEM=OFF`, Roman + Cairo, `-O3`, dead-strip) on macOS arm64 (integrated minus upstream):

| Configuration | Mach-O `__text` Delta | `strip -S -x` Binary | Heap Peak Delta Range | Median Delta |
|---|---:|---:|---:|---:|
| [XJS, color, 64 slots](release.csv) | +31,196 B | 8,402,024 → 8,437,976 B | −9,904 to −1,744 B | −9,488 B |
| [QuickJS, gray, 8 slots](release-quickjs.csv) | +22,812 B | 8,270,408 → 8,305,464 B | −30,840 to +11,008 B | −18,384 B |

```sh
python3 integration/aster/drivers.py "$ORIGINAL" build/original --host
python3 integration/aster/drivers.py "$ASTER" build/product --host
python3 integration/aster/release.py build/original/xf-drivers/xfont \
  build/product/xf-drivers/xfont build/release > build/product.csv
```

### Canvas GC & Allocation Pressure Recovery

- [canvas-collect.patch](patches/canvas-collect.patch) makes XJS explicit GC actually shrink oversized idle pools instead of retaining the old block.
- [canvas-events.patch](patches/canvas-events.patch) separates Canvas resource lifecycle from repeated script compilation; pass `--keep-canvas-tests` to `prepare.py` to keep Aster's original repeated-eval loops intact.
- [canvas-pressure.patch](patches/canvas-pressure.patch) retries an XJS allocation once after evicting idle caches when within instance budget, returning `ASTER_NOMEM` on unrecoverable OOM. Verified via [pressure_test.c](pressure_test.c) and 744 native XJS fault-injection sites.

### 16 MiB Offline Replay & ARMv7 Linux

[compositor-pressure.patch](patches/compositor-pressure.patch) protects in-flight compositor layers during low-memory cache eviction, eliminating all crashes under tight budgets. [budget.py](budget.py) verifies same-budget parity (`--control`, `--reserved`, `--audit`, `--jpeg default`) across 21 720p scenes on macOS arm64 and QEMU Cortex-A7 ARMv7 hard-float (`glibc 2.28`, XJS, Roman NEON).

[release-armv7.csv](release-armv7.csv) compares 70 ARMv7 Release measurements across upstream Aster, compositor-fix-only Aster, and full XFont browser integration (stripped `aster_view_demo` 7,029,052 B → 7,057,724 B, +28 KiB; full-quality 28 frames match byte-for-byte with 1,796–9,956 B lower instance heap peaks):

| 720p Usable Heap & Initial JPEG Limit | Upstream Aster | Compositor Fix Only | Full Integration |
|---|---:|---:|---:|
| 16 MiB, default 512 px | 17 / 21 | 21 / 21 | 21 / 21 |
| 15 MiB, 25 px | 11 / 21 | 21 / 21 | 21 / 21 |
