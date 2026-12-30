# XFont

**简体中文** | [English](README.en.md)

XFont 是一个纯 C11 字体排版与字形栅格化库，覆盖从无堆 MCU 预排版字体包到多字体动态排版、增量编辑、竖排与彩色字形的分层需求。

XFont 输出字形编号、UTF-8 原文范围、26.6 定点坐标和按需生成的位图（A8 灰度或预乘 BGRA），不绑定特定图形后端，可直接与 [Roman](https://github.com/shezw/roman) 等光栅合成器配合使用。段落双向重排、断行与最终绘制由宿主负责。

## 模块分层

按目标平台与功能按需链接，互不强绑定：

| CMake 目标 | 头文件 | 适用场景 | 依赖与特性 |
|---|---|---|---|
| `xfont` | [include/xfont.h](include/xfont.h) | 固定 UI 文案、数字仪表、时钟、MCU/Flash 设备 | 纯 freestanding C11，零堆分配、无外部依赖；Cortex-M4 `-Oz` 下 `.text` 1,228 B、单函数最大栈 64 B |
| `xfont_sfnt`（或 [XFont.cmake](XFont.cmake) `xfont_attach`） | [include/xfont_sfnt.h](include/xfont_sfnt.h) | 无需 FreeType/HarfBuzz 的纯 C11 SFNT/CFF/WOFF/WOFF2 解析、OpenType 塑形与字形光栅化 | 纯 C11 + [Roman](https://github.com/shezw/roman) 光栅器；支持 `XFONT_LITE`（MCU 裁剪 OpenType 表）与 `XFONT_NO_STDLIB_ALLOC`（宿主自定义分配器审计） |
| `xfont_hb` | [include/xfont_hb.h](include/xfont_hb.h) | 基于外部 HarfBuzz/FreeType 的对照实时塑形 | HarfBuzz + FreeType（可选对照后端，默认关闭） |
| `xfont_browser` | [include/xfont_browser.h](include/xfont_browser.h) | 多语言混排、编辑器、竖排、可变字体、彩色字形 | `xfont_hb` + ICU 63+；可选 COLR v1、OpenType SVG、系统字体查找 |
| `xfont-pack` | [tools/pack.c](tools/pack.c) | 构建期将已知文案与 ASCII 字符打包为 `.xfp` | 仅主机端构建使用，离线运行 HarfBuzz + FreeType 并去重 A8 遮罩 |

## 核心功能

### 1. 预排版字体包（XFP1）
- `xf_open` 对只读字节流做一次线性完整校验，支持非对齐访问，直接借用 Flash/ROM 内存，零堆分配。
- `xf_lookup` 按 UTF-8 原始字节精确二分查找整段预塑形结果，不拼接未命中的短语；`xf_glyph` 读取位置与借用遮罩。
- `xf_cells` 为时钟、计数器等场景逐字符查表填充独立可打印 ASCII 字形数组。

### 2. 多字体动态排版与按簇回退
- 通过 `XF_FontSet` 管理有序回退字体列表，`XF_GlyphRun` 可跨多次排版复用，测量、定位与延迟栅格化共享同一结果。
- 使用 ICU 做扩展字素簇切分与文字系统分段，按簇选择支持完整形态（含组合音标、变体选择器、区域旗帜、ZWJ 表情）的字体，并统计 `missing` / `degraded` 簇数。
- 支持 `HB_DIRECTION_LTR` / `RTL` / `TTB` / `BTT` 方向、语言标签、脚本覆盖、子区间排版（保留整行上下文）以及整段 OpenType 特性开关（如 `kern=0,liga=0`）。

### 3. 光标、命中测试与增量编辑
- `xf_run_caret` 与 `xf_run_hit` 以沿行递增的 26.6 坐标完成字节偏移与视觉位置互转，连字优先使用 GDEF 光标表，缺失时按字素均分。
- 开启 `XF_Style.editable = true` 后，可通过 `xf_run_edit` 按 UTF-8 字节范围做增量替换，仅重排受影响区域并复用未改动字形；编辑失败保留原状态，完成后可用 `xf_run_trim` 释放工作区。

### 4. 竖排排版
- 在 `HB_DIRECTION_TTB` / `BTT` 下支持三种字形朝向（`XF_Style.orientation`）：
  - `XF_ORIENT_UPRIGHT`（默认）：使用竖排替代字形与竖向步进。
  - `XF_ORIENT_MIXED`：按 Unicode TR50 逐字素判定，CJK/标点直排，拉丁与数字横排后顺时针旋转 90°。
  - `XF_ORIENT_SIDEWAYS`：整段按横排塑形后顺时针旋转 90°。
- 旋转已作用于 `xf_run_at` 坐标与 `xf_run_bitmap` / `xf_run_raster` 位图，`XF_Position.flags & XF_SIDEWAYS` 仅用于标识朝向。

### 5. 字体来源、可变字体与系统字体
- `XF_Face` 支持文件路径（`xf_face_path`）、只读内存借用（`xf_face_memory`）与自定义随机读流（`xf_face_stream`），可从同一份字体源挂载多个字号、TTC 成员索引和可变字体坐标（最多 32 轴）。
- 通过 `XF_Limits` 分别限制源文件大小、展开后 SFNT 字节数与 FreeType 堆分配峰值，并可用 `xf_face_usage` 查询实时与峰值占用；内置 SFNT/TTC/WOFF/WOFF2 容器头预检。
- 开启 `-DXFONT_SYSTEM=ON` 后提供显式本机字体查找（`xf_fonts_load_local` / [include/xfont_system.h](include/xfont_system.h)），Apple 平台使用 CoreText，其他平台使用 Fontconfig，严格按完整名或 PostScript 名匹配，不做隐式替代。

### 6. 彩色字形
- `xf_run_bitmap` 返回 `XF_A8`（灰度遮罩）或 `XF_BGRA`（预乘透明 BGRA），支持调色板选择与 `0xRRGGBB` 前景色。
- 默认支持 COLR v0/CPAL 以及位图字体（CBDT/sbix 需启用 PNG 的 FreeType，自动选档并重采样）。
- 可选 `-DXFONT_COLRV1=ON`：通过 HarfBuzz Raster 14.2+ 渲染 COLR v1 渐变与变换图。
- 可选 `-DXFONT_OTSVG=ON`：通过独立动态库 `xfont_svg`（librsvg 2.48+、Cairo、Expat、zlib）按需读取 SFNT `SVG ` 表并渲染静态 OpenType SVG 图层，支持共享大文档的顶层按需索引与缓存淘汰。

## 仓库结构

```text
.
├── include/            # 公开 C11 头文件（xfont*.h）
├── src/                # 全部 C11 实现源码与内部头文件（xfont / xfont_hb / xfont_browser / system / otsvg / colrv1）
├── cmake/              # 可选子模块配置（OpenTypeSVG.cmake、SystemFonts.cmake）
├── tools/              # 主机端 XFP1 打包工具（pack.c）
├── examples/           # 可运行 C11 示例（label / live / browser / specimen / vertical）
├── tests/              # 单测、逐字形一致性基准、动态排版/编辑/彩色/系统字体测试与合成字库脚本
├── integration/aster/  # Aster 浏览器引擎可选接入脚本、补丁与复测套件
├── CMakeLists.txt      # CMake 构建入口
└── verify.sh           # 一键构建、测试、Sanitizer 检查与 Cortex-M4 交叉编译脚本
```

## 快速开始

### 预排版只读包（零堆）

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
        /* glyph.mask 直接借用 pack，A8 格式，stride = glyph.width */
    }
}
```

### 单字体实时塑形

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
        /* 在下一次调用前完成合成或拷贝 glyph.mask */
    }
    xf_live_close(font);
}
```

### 多字体回退、编辑与彩色位图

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

更多完整示例见 [examples/label.c](examples/label.c)、[examples/live.c](examples/live.c)、[examples/browser.c](examples/browser.c)、[examples/specimen.c](examples/specimen.c) 与 [examples/vertical.c](examples/vertical.c)。

## 构建

需要 C11 编译器与 CMake 3.18+。

| CMake 选项 | 默认值 | 说明 |
|---|---|---|
| `XFONT_TESTS` | `OFF` | 编译无依赖的 `xfont-unit-check` 单元测试并注册 `ctest` |
| `XFONT_HARFBUZZ` | `OFF` | 构建 `xfont_hb`（需 HarfBuzz + FreeType） |
| `XFONT_BROWSER` | `OFF` | 构建 `xfont_browser`（另需 ICU 63+） |
| `XFONT_TOOLS` | `OFF` | 构建 `xfont-pack`、示例程序与集成测试 |
| `XFONT_COLRV1` | `OFF` | 启用 COLR v1 渲染（需 `XFONT_BROWSER=ON` 与 `harfbuzz-raster` 14.2+） |
| `XFONT_OTSVG` | `OFF` | 启用 OpenType SVG 动态库 `xfont_svg`（需 `librsvg-2.0>=2.48`、Cairo、Expat、zlib） |
| `XFONT_SYSTEM` | `OFF` | 启用本机系统字体查找（`XFONT_SYSTEM_BACKEND=AUTO\|CORETEXT\|FONTCONFIG`） |
| `XFONT_ROMAN` | `../roman` | 指定含 `dist/roman_amalgamation.c` 的 Roman 目录以构建 `xfont-specimen` / `xfont-vertical` |

```sh
# 1. 仅核心 XFP1 读取器与单元测试（零外部依赖）
cmake -S . -B build/core -DCMAKE_BUILD_TYPE=MinSizeRel -DXFONT_TESTS=ON
cmake --build build/core
ctest --test-dir build/core --output-on-failure

# 2. 主机打包器、实时塑形与示例
cmake -S . -B build/host -DCMAKE_BUILD_TYPE=Release -DXFONT_TOOLS=ON
cmake --build build/host
build/host/xfont-pack NotoSans-Regular.ttf 24 examples/labels.txt build/ui.xfp en '0123456789:.'
build/host/xfont-label build/ui.xfp 'office'
build/host/xfont-live NotoSans-Regular.ttf 'office'

# 3. 浏览器动态排版与完整检查目标
cmake -S . -B build/browser -DCMAKE_BUILD_TYPE=Release -DXFONT_BROWSER=ON -DXFONT_TOOLS=ON
cmake --build build/browser
```

## 验证

在拥有 Noto 测试字体（`NotoSans-Regular.ttf`、`NotoNaskhArabic-Regular.ttf`、`NotoSansDevanagari-Regular.ttf`、`NotoSansCJKsc-Regular.otf`）的目录上运行 [verify.sh](verify.sh)，将同时执行 Release 与 ASan/UBSan（`-Wall -Wextra -Werror`）校验、多语种一致性对比、非法输入拒绝检查以及 Cortex-M4 freestanding 交叉编译：

```sh
# 基础验证（XFP1 + HarfBuzz 实时一致 + Cortex-M4）
./verify.sh /path/to/fonts

# 完整浏览器验证（需 ICU 与 fonttools[woff]；可选设置 XFONT_TEST_COLRV1 / XFONT_TEST_OTSVG）
./verify.sh /path/to/fonts --browser
```

## Aster 集成

[integration/aster/README.md](integration/aster/README.md) 包含面向 Aster 引擎的可选 CMake 接入脚本、浏览器文字/缓存/彩色字形补丁、应用字库裁剪脚本以及桌面与 ARMv7 复测说明。

## 许可

[BSD-3-Clause](LICENSE)。字体文件与外部第三方依赖由使用者自行提供并遵循各自许可。
