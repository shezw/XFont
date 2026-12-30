# XFont

XFont 是纯 C11 字体排版与字形栅格化库，给 C 程序提供字形编号、UTF-8 原文范围、26.6 定点位置和按需生成的位图。可以交给 [Roman](https://github.com/shezw/roman) 合成。宿主负责断行和段落双向排序，按需选择预排版、单字体实时塑形或带回退的动态排版。

| 场景 | 入口 | 运行时成本 |
|---|---|---|
| 固定文案 | `xf_lookup` | 在只读包中二分查找整段 UTF-8，零堆分配、独立编译无外部依赖 |
| 数字仪表、时钟 | `xf_cells` | 调用方提供字形数组，逐个使用独立的可打印 ASCII 字符 |
| 输入框、动态曲名 | `xf_live_shape` / `xf_hb_shape` | 使用 HarfBuzz 和 FreeType，复用一个塑形缓冲区 |
| 混合字体、编辑、竖排 | [`xf_run_shape`](examples/browser.c) | 按字素选字体，测量和定位共享结果，取位图时才栅格化 |

## Aster

[接入与复现](integration/aster/README.md) 覆盖中文点餐、咖啡机、播放器和特效示例。动态文字使用 Aster 已有的 HarfBuzz 和 FreeType。构建时可为文案已知的应用补字、裁剪字体。在 28 个首屏和切页场景中，裁剪版均无缺字，与补齐相同符号的完整字体对照逐像素一致。中文点餐 React 版的字体资源从 16.39 MiB 降至 543 KiB。

浏览器补丁提供按字素回退、表单语言、CSS OpenType 选项、可变字重和宽度、彩色字形、可选系统字体及延迟加载支持。XJS 与 Roman 的 [28 场跟踪记录](integration/aster/cache.csv) 中，短文本缓存优化后主塑形调用从 2,706 降至 1,934 次。[同字库 Release 实测](integration/aster/release.csv) 的实例堆峰值差中位数为 −9,488 B，macOS arm64 宿主剥离符号后增加 35,952 B。独立的增量编辑和竖排接口供宿主调用，Aster 仍负责 DOM 布局、双向分段与绘制。

## C11 接口

核心静态库 `xfont` 仅包含 [c/xfont.c](c/xfont.c) 与 [c/xfont.h](c/xfont.h)，遵循 freestanding C11，零堆分配且不依赖标准库实现。完整示例见 [读取字体包](examples/label.c)、[实时塑形](examples/live.c) 和 [Roman 多语言样张](examples/specimen.c)。

```c
#include "xfont.h"
#include <assert.h>

void inspect(const uint8_t *flash, size_t len) {
    XF_Font font;
    XF_Run run;
    XF_Glyph glyph;
    assert(xf_open(&font, flash, len));
    assert(xf_lookup(&font, "office", 6, &run));
    for (size_t i = 0; i < run.count; ++i) {
        assert(xf_glyph(&run, i, &glyph));
        /* glyph.mask 借用 flash，行距是 glyph.width。 */
    }
}
```

`xf_open` 校验表和全部区间。包在所有引用结束前须保持有效且内容不变。`xf_lookup` 精确匹配原始字节，未命中返回 false 并清空 run。字形按视觉顺序排列，`cluster` 指向原文 UTF-8 字节位置。整段的 `advance` 可直接测宽。位图轴承 `left`、`top` 以像素计，`offset_y` 向上为正。空格可能只有前进量。`xf_cells` 将连续可打印 ASCII 字符逐个查表填充到调用方提供的 `XF_Glyph` 数组。

```c
#include "xfont_hb.h"
#include <assert.h>
#include <string.h>

void inspect_live(const char *path, const char *title) {
    XF_Live *font = xf_live_open(path, 24);
    assert(font != NULL);
    XF_LiveMetrics m;
    assert(xf_live_shape(font, title, strlen(title), "ar", &m));
    XF_Glyph glyph;
    for (size_t i = 0; i < m.count; ++i) {
        assert(xf_live_glyph(font, i, &glyph));
        /* 在下一次使用 font 前完成绘制，或显式复制遮罩。 */
    }
    xf_live_close(font);
}
```

实时模式链接 `xfont_hb` 及其依赖。每个 `XF_Live` 实例独占一个字体和当前段，使用后调用 `xf_live_close` 释放。需要提供已有 `FT_Face`、显式方向、文字系统、语言和 OpenType 特性时，可通过 [xfont_hb.h](c/xfont_hb.h) 直接使用 `XF_HB`（`xf_hb_init` / `xf_hb_shape` / `xf_hb_raster`）。字号在实例生命期内固定。

## 动态排版

独立使用时链接 `xfont_browser`，接口见 [c/xfont_browser.h](c/xfont_browser.h) 与 [示例](examples/browser.c)。该目标使用 ICU 分段。Aster 适配复用宿主的分段实现，无需再链接此目标。

```c
#include "xfont_browser.h"
#include <assert.h>

void inspect_line(const char *latin, const char *cjk) {
    XF_FontSet *fonts = xf_fonts_create();
    assert(fonts && xf_fonts_add_path(fonts, latin, 32) && xf_fonts_add_path(fonts, cjk, 32));
    XF_GlyphRun *run = xf_run_create();
    assert(run != NULL);
    XF_Style style = {
        .direction = HB_DIRECTION_LTR,
        .language = hb_language_from_string("zh-Hans", -1)
    };
    const char *text = "office中文";
    assert(xf_run_shape(run, fonts, text, 12, 0, 12, &style));
    const XF_Position *p = xf_run_at(run, 0);
    assert(p != NULL);
    xf_run_destroy(run);
    xf_fonts_destroy(fonts);
}
```

一个 `XF_FontSet` 可供多份 `XF_GlyphRun` 结果顺序使用。每次 `xf_run_shape` 替换当前结果，失败清空。绘制前保持字体集合存活。按视觉顺序读取的 `start` 和 `end` 是整行 UTF-8 字节范围，右端不包含在内。遇到缺字，`XF_Metrics.missing` 和 `degraded` 分别给出无字形和只能显示基本形式的簇数。通过 `XF_Style.features` 可控制整段 OpenType 特性。混排方向由宿主分段，再用 `start`、`length` 指定整行中的范围，方向支持 `HB_DIRECTION_LTR`、`RTL`、`TTB`、`BTT`。

`xf_run_caret` 和 `xf_run_hit` 使用沿行向右或向下递增的 26.6 坐标。连字优先读取 GDEF 光标位置，没有可用数据时在字素间均分。字形位置保留 HarfBuzz 的 Y 轴向上约定。`xf_run_raster` 和 `xf_run_bitmap` 返回的像素借用字体槽，下一次使用同一字体前应完成合成。

### 竖排

```c
XF_Style style = {
    .direction = HB_DIRECTION_TTB,
    .language = hb_language_from_string("zh-Hans", -1),
    .orientation = XF_ORIENT_MIXED
};
assert(xf_run_shape(run, fonts, text, len, 0, len, &style));
```

`HB_DIRECTION_TTB`、`HB_DIRECTION_BTT` 支持以下三种字形朝向。`orientation` 零初始化时保留原有行为。

| 朝向 | 排版结果 |
|---|---|
| `XF_ORIENT_UPRIGHT`（默认） | 使用字体的竖排替代字形和竖向间距 |
| `XF_ORIENT_MIXED` | 依照 [Unicode 竖排方向](https://www.unicode.org/reports/tr50/) 逐字素判断。中文和标点取竖排形式，英文按横排保留字距和连字后顺时针旋转 90° |
| `XF_ORIENT_SIDEWAYS` | 全段按横排塑形后顺时针旋转 90° |

`xf_run_at`、`xf_run_bitmap` 和 `xf_run_raster` 已包含旋转。`p->flags & XF_SIDEWAYS` 仅用于识别朝向。向下为正的画布使用 `pen_y -= p->advance_y` 推进。旋转时临时分配一份目标位图，完成后释放原位图，不做插值。[C11 与 Roman 样张](examples/vertical.c) 演示了三种朝向及绘制坐标。宿主负责列位置、断行和双向分段，Aster 网页的 CSS 竖排布局仍需宿主接入。

调用方请将 `XF_Style` 零初始化，按需设置 `orientation`。

### 文字编辑

对需要连续输入的完整单向行显式打开编辑模式（`XF_Style.editable = true`）。下例将南山区改成福田区，位置和删除长度按 UTF-8 字节计。替换不能从一个码点中间开始或结束。改变书写方向、语言或样式时重新调用 `xf_run_shape`。

```c
XF_Style style = { .direction = HB_DIRECTION_LTR, .editable = true };
assert(xf_run_shape(run, fonts, "深圳市南山区", 18, 0, 18, &style));
XF_EditStats stats;
assert(xf_run_edit(run, 9, 6, "福田", 6, &stats));
xf_run_trim(run);
```

`xf_run_edit` 成功后，原有 `xf_run_at`、`xf_run_caret`、`xf_run_hit` 和 `xf_run_bitmap` 读取新行。失败保留旧行。编辑模式保留文本与特性列表，第一次改动时再为候选结果分配工作区。完成后可用 `xf_run_trim` 清掉内容并释放工作区。只读排版和局部子区间不保存可编辑文本。编辑期间保持字体集合存活，新增字体会让下一次编辑重新选字库，包括替换成原文的情况。

每次编辑仍会检查整行字素和文字系统，更新位置与光标。未改动的完整文字段只有在字体、脚本、边界和上下文相同时才会复用。编辑模式在两侧各为 HarfBuzz 保留最多 32 字节的完整码点上下文。单字体单脚本的长行还能在新旧结果都允许拼接、相邻字形一致的位置连接。不能确认时整段重排。

`XF_EditStats.shaped_bytes` 为提交给主塑形器的字节数，包含重试，不含回退探测。`reused_glyphs` 为复用的字形数。用 `xfont-edit-check "$FONTS" build/fixtures 2500` 的固定输入对照全量排版，12 组共 30,000 次编辑的字形、簇标记、坐标、度量和光标结果相同。中文横排提交 84,060 / 2,426,046 字节，混合文字横排 183,407 / 6,444,594 字节，混合文字竖排（从上至下）181,990 / 6,217,185 字节。连续无空格的阿拉伯文和天城文样本没有可用的局部拼接点。这些计数只对应独立排版接口，Aster 的 DOM、双向分段和行布局由宿主负责。

在 macOS arm64 的 Release 构建中，固定种子跑三轮 [edit.c](tests/edit.c)，每轮分别累加两种调用的进程 CPU 时间，取三轮中位数。下表每行对应 2,500 次编辑，两侧都启用可编辑模式。测试复用已打开的同一字体集合，先编辑再全量排版，计时排除结果核对、绘制和 DOM 更新。

| 输入 | 增量编辑 | 全量重排 |
|---|---:|---:|
| 拉丁文与连字 | 120.4 ms | 243.3 ms |
| 中文横排 | 56.5 ms | 159.5 ms |
| 中文、拉丁文、表情与多文字系统混排 | 178.5 ms | 2,014.0 ms |

### 彩色字形

`xf_run_bitmap(run, i, 0, 0x112233, &image)` 填充 `XF_Bitmap`。按 `stride` 字节换行。格式 `XF_A8`（1）是灰度遮罩，`XF_BGRA`（4）是[预乘透明度的 BGRA](https://freetype.org/freetype2/docs/reference/ft2-basic_types.html#ft_pixel_mode)。像素借用到下次使用同一字体。调色板和前景色仅参与绘制。整段不透明度在合成时处理。

支持 COLR v0/CPAL，位图依赖 FreeType 启用对应解码器，例如 CBDT 和 sbix 的 PNG。固定字号优先选择不小于目标的最小位图，超出时用最大档，按目标字号重新采样。位置始终使用请求字号，缩放后的单边上限为 8,192 像素。独立 XFP1 包仍为灰度。

启用 `XFONT_BROWSER` 后可加 `-DXFONT_COLRV1=ON`，需要 [HarfBuzz Raster](https://harfbuzz.github.io/harfbuzz-hb-raster.html) 14.2 或更高版本。绘制沿用同一个字体的轴坐标，处理 [COLR v1](https://learn.microsoft.com/en-us/typography/opentype/spec/colr) 渐变、变换、调色板和前景色。绘制前要求输出单边不超过 4,096 像素且总计不超过 4,194,304 像素。独立模式的 `freetype_bytes` 只限制 FreeType 分配，HarfBuzz 内部临时图层另计。

把 `XFONT_TEST_COLRV1` 设为 [Noto COLRv1](https://github.com/googlefonts/noto-emoji/tree/v2.047/fonts) 文件路径后运行 `./verify.sh "$FONTS" --browser`。测试检查横向和纵向渐变、负边距、前景色、调色板切换及超限后的恢复。另在 32 px 遍历 Noto 2.047 的 3,845 个和 2.055 的 4,012 个彩色绘图记录，均生成可见的预乘像素。这个遍历只检查输出非空和通道范围。

桌面端可独立加 `-DXFONT_OTSVG=ON`，依赖 FreeType、HarfBuzz、pkg-config、[librsvg 2.48+](https://gnome.pages.gitlab.gnome.org/librsvg/Rsvg-2.0/method.Handle.render_layer.html)、Cairo、[Expat](https://libexpat.github.io/doc/api/latest/) 和 zlib。发布时随应用提供 `xfont_svg` 动态库。按 [OpenType SVG](https://learn.microsoft.com/en-us/typography/opentype/spec/svg) 的 `glyphN` 选择静态图层，保留基线、变换、透明度、`viewBox` 和 `currentColor`。不提供脚本、动画或 CPAL 样式变量映射。

每个塑形实例最多保留一份已解析的 SVG 文档。单份文档的输入和解压后大小各限 16 MiB，未启用、缺少目标图层、格式不支持或文档超限时使用原轮廓。以基线原点为中心的绘制区域单边最多 4,096 像素，总计不超过 4,194,304 像素，超限返回绘制错误。此限制不包含第三方解析器的内存。将 `XFONT_TEST_OTSVG` 设为 [Google Fonts 测试字体](https://github.com/googlefonts/color-fonts/tree/main/fonts) 中 `noto-picosvgz.ttf` 的路径，运行 `./verify.sh "$FONTS" --browser` 可覆盖共享文档、gzip、前景色、缺层回退、容量和全字库可见性检查。

[按需读取器](c/otsvg.c) 使用 [FreeType 的 SFNT 接口](https://freetype.org/freetype2/docs/reference/ft2-truetype_tables.html#ft_load_sfnt_table) 读取文档目录及当前字形所需的文档。不同区间指向相同字节时共享解析结果。外部 FreeType 的配置可能在打开字体时另外保留整表，Aster 内置版在开启此选项时关闭预加载。

多个字形共用大文档时，若字形组与 `defs` 位于顶层且引用可解析，[索引](c/svg_index.c) 只取当前组及其依赖。带样式表、嵌套视口等复杂文档仍交给 librsvg 整体解析。索引模式按最近使用顺序保留至多 16 个图层，按提取后的 XML 合计 128 KiB，单层超出时只保留该层。第三方对象的实际内存会大于 XML 字节数。

对照 `540abf1` 的整文档解析，macOS arm64 Release 上使用 `noto-picosvgz.ttf`、`noto_flags-picosvgz.ttf` 和 `noto-untouchedsvgz.ttf`，32 px 的 7,637 条记录逐项比较，像素、尺寸、行距与位置均相同。独立进程遍历第一份字体时，单次峰值 RSS 从 275,300,352 B 降至 68,468,736 B。不同字体、宿主和页面应独立测量。

### 字体来源与实例

单次使用可以直接调用 `xf_fonts_add_path(fonts, path, 32)` 或 `xf_fonts_load_path`。同一文件需要多个字号、不同轴值或 TTC 索引时，先用 `xf_face_path` / `xf_face_memory` / `xf_face_stream` 打开 `XF_Face`，再通过 `xf_fonts_add_face(fonts, face, &spec)` 附加实例。每个实例保留独立的 FreeType 与 HarfBuzz 字体状态。轴值按字体范围截取，后面的同名项优先，某个后备字体没有的轴会跳过。最多 32 个轴。

- `XF_Limits` 依次限制源文件（`input_bytes`）、展开后字体（`sfnt_bytes`）及该来源的 FreeType 分配（`freetype_bytes`）。零表示不额外设限。较大的文件按需读取。
- `xf_face_memory` 借用只读字节，`xf_face_stream` 支持随机读取回调，允许短读。输入和回调上下文都应保持有效，直到 `xf_face_close` 返回 true。先销毁使用该来源的集合。来源和关联集合供同一线程顺序使用。
- `xf_face_usage(face).peak` 只计算 FreeType 分配及其块头。HarfBuzz、ICU、第三方解压器自身分配、调用方输入和输出数组另计。WOFF2 需要启用 Brotli 的 FreeType。头部检查用于识别容器和执行预算，不能代替对公网字体的净化与隔离。
- `XF_SourceStatus` 表示来源或添加状态：0 成功（`XF_SOURCE_OK`），1 输入无效，2 超限，3 读取失败，4 后端不支持，5 内存分配失败，6 未找到指定的系统字体。延迟读取或 FreeType 分配失败后需重建对应实例，避免再次使用未完整加载的表。

### 系统字体

浏览器库默认关闭本机字体查找。配置 `-DXFONT_SYSTEM=ON` 后，宿主可显式调用 `xf_fonts_load_local`。Apple 平台使用 CoreText，其他平台使用 Fontconfig。构建时可指定 `-DXFONT_SYSTEM_BACKEND=FONTCONFIG`。传完整名或 PostScript 名，只在名称匹配时打开对应成员。未命中不会自动换成默认字体。宿主应先决定允许使用哪些名称。系统字体服务的内存独立于 FreeType 预算。

测试程序接受安装字体的 PostScript 名与完整名，每两个参数一组。例如 `xfont-system-check Menlo-Bold "Menlo Bold"` 会核对实际打开的字体名称、输入限制、塑形和绘制。

## 构建

默认 CMake 目标 `xfont` 仅编译纯 C11 独立读取器（[c/xfont.c](c/xfont.c) 与 [c/xfont.h](c/xfont.h)），无需任何外部依赖。开启 `-DXFONT_TESTS=ON` 可独立编译并运行 `ctest` 单元测试。

```sh
cmake -S . -B build/core -DCMAKE_BUILD_TYPE=MinSizeRel -DXFONT_TESTS=ON
cmake --build build/core
ctest --test-dir build/core --output-on-failure

# 宿主工具需带 hb-ft 的 HarfBuzz、FreeType 及开发头文件。
cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Release -DXFONT_TOOLS=ON
cmake --build build/host
build/host/xfont-pack NotoSans-Regular.ttf 24 examples/labels.txt build/ui.xfp en '0123456789:.'
build/host/xfont-label build/ui.xfp 'office'
build/host/xfont-live NotoSans-Regular.ttf 'office'

# 浏览器目标另需 ICU 63+ 和 HarfBuzz 4+。测试用的合成字体由 fontTools 生成。
cmake -S . -B build/unicode -DXFONT_BROWSER=ON -DXFONT_TOOLS=ON
cmake --build build/unicode
python3 tests/make_fonts.py build/fixtures --latin "$FONTS/NotoSans-Regular.ttf"
build/unicode/xfont-browser-check "$FONTS" build/fixtures
build/unicode/xfont-face-check build/fixtures "$FONTS" latin.woff2
build/unicode/xfont-color-check build/fixtures
build/unicode/xfont-edit-check "$FONTS" build/fixtures
build/unicode/xfont-browser "$FONTS/NotoSans-Regular.ttf" "$FONTS/NotoSansCJKsc-Regular.otf" build/fixtures/variable.ttf build/fixtures/layers.ttf

# 同级有带 C11 单文件分发（dist/roman_amalgamation.c）的 roman 或配置了 -DXFONT_ROMAN=/path/to/roman 时可生成样张
cmake --build build/unicode --target xfont-specimen xfont-vertical
build/unicode/xfont-vertical "$FONTS/NotoSans-Regular.ttf" "$FONTS/NotoSansCJKsc-Regular.otf" >build/vertical.ppm
```

打包器输入为 UTF-8，每行一段，保留空格，忽略空行、合并重复段。最后两个参数为可选语言和独立字符。单包对应一个 face 的默认实例和一个整数像素字号。仅支持可栅格化的灰度轮廓字形，遇缺字或超限会拒绝打包。固定包保存 HarfBuzz 结果和去重后的遮罩，设备无需链接这两个宿主依赖。长文、大字集或许多字号需实测总资源成本。

## 验证

`cmake -S . -B build/core -DXFONT_TESTS=ON && cmake --build build/core && ctest --test-dir build/core` 可在无字体依赖下独立运行核心单元测试。完整验证运行 `./verify.sh /path/to/fonts`，目录内放置 NotoSans-Regular.ttf、NotoNaskhArabic-Regular.ttf、NotoSansDevanagari-Regular.ttf 和 NotoSansCJKsc-Regular.otf。脚本需要 Clang 和 LLVM 工具。设置 `ROMAN_ROOT` 或在相邻目录放置带 `dist/roman_amalgamation.c` 的 roman 后会额外生成多语言和竖排样张。

加 `--browser` 会为同一套字体生成测试用的 WOFF2、字体集合、可变字体及两种彩色字体，同时运行 Release 与 ASan/UBSan 下的完整动态接口测试。需要 ICU、带 PNG 的 FreeType 和安装了 `fonttools[woff]` 的 Python。可用 `XFONT_TEST_PYTHON` 指定解释器，用 `XFONT_EDIT_ROUNDS` 指定每组编辑次数，默认 350。提供 `AsterIcons-ttf.woff2` 时额外验证该文件的容器头和容量边界。独立测试只读取 WOFF2 容器头，真实网页解码和字体切换由 [Aster 加载测试](integration/aster/loading.py) 覆盖。

macOS arm64，HarfBuzz 14.4.0，FreeType 2.14.3。19 条输入、97 个字形的编号、簇、位置、轴承及 A8 覆盖逐项对照通过，涵盖拉丁连字、组合标记、阿拉伯文、天城文和中文。Release 与 ASan/UBSan 生成的资产逐字节一致。Cortex-M4 交叉编译 `-Oz`（freestanding C11）的读取器 `.text` 为 1,228 B，另有 `.ARM.exidx` 72 B、`.data` 0 B，单函数最大静态栈 64 B，不含字库和最终链接开销。

[基准](tests/parity.c)复用已加载的字体，比较每次实时塑形与预排版命中后遍历字形。预热后交替运行 7 轮，每轮 20,000 段取中位数。双方均不计光栅化和合成。这个比较只说明预计算的收益，不能推算应用帧率或动态文字提速。

## 许可

[BSD-3-Clause](LICENSE)。字体和外部依赖由使用者另行提供，保留各自许可。
