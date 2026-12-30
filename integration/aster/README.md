# Aster 中的 XFont

**简体中文** | [English](README.en.md)

[接入脚本](XFont.cmake)复用 Aster 的字体对象、分配器、字体回退、ICU 双向排版和缓存。XFont 的 [实时后端](../../src/xfont_hb.c) 接收完整行的 UTF-32 上下文及需要塑形的范围，保留文字系统、语言、方向、首尾标志和按码点编号的簇。FreeType 按 Aster 传入的 26.6 字号及合成字重栅格化。绘制仍由 Aster 所选图形后端完成。该路径链接 Aster 自带的 HarfBuzz 和 FreeType，适用于动态文本。

CMake 在构建目录生成 layout.c、raster.c 的适配副本，保留上游文件。适配依赖 Aster 内部接口，遇到不识别的源码版本会停止配置。只使用预排版资产的设备可独立链接 [纯 C11 读取器](../../src/xfont.c)。

## 浏览器接入

宿主只替换塑形和栅格化调用时可以直接指向 Aster。需要网页 CSS、表单语言和缓存联动时，先在 XFont 根目录准备一份独立源码树。脚本要求新目录，按补丁顺序应用，无法匹配时停止。它不修改 Aster 原目录。

```sh
python3 integration/aster/prepare.py "$ASTER" build/aster-browser
export ASTER="$PWD/build/aster-browser"
```

浏览器版本将 `font-kerning`、`font-feature-settings` 和 `font-variant-ligatures/caps/numeric/east-asian/position` 对应的长属性传给同一次 HarfBuzz 塑形。每个显式列表最多 32 项，靠后的显式设置覆盖高层选项和同名项。不使用这些属性时无需为每个 CSS 节点分配额外的选项表。布局缓存比较设置内容，短文本和固有宽度缓存遇到非默认设置时绕过。输入框、占位符、多行文本框、下拉框及图片替代文字沿用节点语言。补丁基于 Aster fe9dab9 的本地开发树，沿用其 [BSD-3-Clause](patches/LICENSE) 许可，原版权声明随源码树保留。

### 可变字体

按 [CSS Fonts 的 font 简写](https://www.w3.org/TR/css-fonts-4/#font-prop)，`font: italic small-caps 600 condensed 40px/72px VF` 可指定小型大写与宽度关键词。宽度百分比请写在 `font-stretch` 或 `font-width` 长属性上。小型大写使用字体的 `smcp` 替换。浏览器补丁同时处理 CSSOM 和 Canvas 的简写，Canvas 忽略行高。合成的三轴测试字体中，四个 `e` 在 40 px 时的压缩、常规、扩展宽度分别为 48、80、120 px。

继承属性 [`font-synthesis-weight: none`](https://www.w3.org/TR/css-fonts-4/#font-synthesis-weight) 关闭合成粗体。它不参与 `font` 的隐式重置，仍允许使用字体提供的 `wght` 轴。

已选中的字体若提供相应轴，`font-weight`、`font-stretch` 长属性、斜体和倾斜样式会设置轴值。按 [CSS Fonts 4](https://www.w3.org/TR/css-fonts-4/#font-optical-sizing-def) 的光学尺寸规则，自动模式使用 CSS 字号，`none` 保留默认轴值。最后应用 `font-variation-settings`，同名轴取末项，坐标限制在字体给出的区间。轴先参与 `ch` 和 `ex` 度量。每段保留实际使用的坐标，绘制、重绘和位图复用都检查同一实例。

用 `tests/make_fonts.py` 生成测试字体后，给 `browser.py` 传 `--fixtures build/fixtures`。测试覆盖显式轴、高层属性、同一行交替字重和 `2ch` 布局。也可用 `--variable-cjk /path/to/NotoSansCJKsc-VF.ttf` 检查真实中文字体。与短文本缓存阶段相比，本轮 28 场对照增加 674 到 1,554 字节实例堆峰值，塑形次数、位图加载量和像素都相同。对照期间如果 Roman 开发树更新，可给两边的 `drivers.py` 传相同的 `--roman-object /path/to/roman.c.o` 固定绘制版本。

### 动态文本和按簇回退

主字体裁剪后，运行期输入的地址、联系人等内容仍需可用的后备字库。按 CSS 家族列表顺序声明，例如 `font-family: AppSubset, RegionalFallback`。未声明的字库不会自动加入包。Aster 自带的宿主字体也会参与回退，验证缺字时须检查宿主实际注册的文件。

单码点沿用原有 cmap 缓存。对多码点字素，网页的字体请求和最终排版都用 HarfBuzz 检查能否组合。命中顺序为完整字形、保留基字的呈现、覆盖最多的候选。支持组合重音、UVS、区域旗帜和常用 emoji ZWJ 序列。无可用字体时保留缺字结果供上层诊断。探测使用簇本身，最终塑形仍将连续同字体文本合并，带上整行上下文。合成单字形用作 emoji 序列的优先条件，多字形呈现可能降到次选。

### 彩色文字

浏览器接入默认打开 `XFONT_COLOR`，复用 Aster 的 PNG 库解码 CBDT 位图。使用外部 FreeType 时由外部库提供彩色字体与 PNG 支持。COLR v0 默认使用第一个调色板，前景色图层按 CSS 文字色区分缓存。BGRA 预乘像素按四字节计费，透明度只在合成时应用。GPU 单通道字形图集遇到彩色或可变字形返回 `ASTER_UNSUPPORTED`，当前验证使用 Roman 的 CPU 路径。

`browser.py --fixtures build/fixtures` 比较 20、40 和 60 px 的分层字体与 40 px 位图字体的整帧输出，同时验证半透明叠加和同页交替前景色。只需要灰度时，配置 `-DXFONT_COLOR=OFF` 并为该测试添加 `--no-color`。

加 `-DXFONT_COLRV1=ON` 时使用 Aster 自带的 HarfBuzz Raster 和原有分配器，保留 `XFONT_COLOR=ON`。在跟踪构建的 `browser.py` 命令加 `--fixtures build/fixtures --colrv1`，会检查渐变方向、平移边界和颜色缓存。默认不编入此绘制器。macOS arm64 Release 的同一组 XJS 宿主对象，仅更换绘制器和 HarfBuzz 后，`__TEXT` 增加 180,224 B，可执行文件从 9,000,824 B 变为 9,274,072 B。实际目标需重新链接测量。

桌面宿主另可开启 `-DXFONT_OTSVG=ON`，保留 `XFONT_COLOR=ON`。动态库与依赖见 [SVG 绘制说明](../../README.md#彩色字形)。这条路径会在实例堆之外使用系统 librsvg、Cairo 和 GLib，需单独核对进程内存。运行 `browser.py` 时加 `--fixtures build/fixtures --otsvg`，验证 20、40 和 60 px 的 SVG 结果与 COLR v0、CBDT 整帧一致，并检查同页换色。可与 `--colrv1` 同时使用。两项均默认关闭。

使用 [Google Fonts 测试字体](https://github.com/googlefonts/color-fonts/tree/main/fonts) 复测实际图片时，执行 `python3 integration/aster/svg.py build/web/xf-drivers/xfont /path/to/color-fonts/fonts build/svg-frames`。脚本在 788 × 124 的 Roman 页面显示 8 个 72 px 表情。每格检测彩色像素，比较 8 MiB 与 unlimited 两档的原始画面，并检查释放结果。

macOS arm64 XJS 跟踪版使用内置 FreeType，两个档位的像素与 `540abf1` 版本的 unlimited 对照相同。以下是 8 MiB 档的一次离线运行，画布另占 390,848 B。系统库内存计入进程 RSS，只看实例堆会低估桌面 SVG 所需的内存。

| 字体 | 实例堆峰值 | 进程峰值 RSS |
|---|---:|---:|
| noto-picosvgz.ttf | 4,183,551 B | 46,366,720 B |
| noto-untouchedsvgz.ttf | 2,655,826 B | 40,566,784 B |

### 缓存预算

短文本缓存最多保留 32 字节 UTF-8 输入，完整比较原文、字体身份、字号、文字系统和语言。只复用独立的整行 LTR 文本，跳过光标、边界、可变字体和显式 OpenType 设置。每次最多查 4 个相邻槽，满时淘汰其中最久未使用的一条。

每槽在 arm64 上为 232 字节。没有偏移时可存 32 个字形，有偏移时同一块空间最多保留 16 个字形及各自的横纵偏移。字形编号、26.6 步进或偏移不能无损放进 16 位字段时，使用原精度正常排版并跳过写入缓存。[位置回归](cache_test.c) 比较带光标的独立排版、首次请求和重复请求，包含叠加音标、16 与 17 字形边界和 1,024 px 大字。

`aster_text_cache_limit` 可以独立设置位图、布局、字体流预算。前两者收紧时按最近使用顺序淘汰，调用方仍持有的布局继续有效。字体流按整页分配，调整时先释放旧页，分配失败返回 `ASTER_NOMEM` 并退回直接读取。`aster_text_cache_usage` 可读取占用。短文本槽属于固定内存，清空时只丢弃内容。

在同版本 XJS、Roman 和相同裁剪字库上，[逐场数据](cache.csv) 对比早期适配和当前浏览器版本。28 场主排版调用从 2,706 次降到 1,934 次，减少 28.5%。计数只包含 `xf-run`，不含按簇选字库的探测。该对照衡量调用量，无法推算帧率。实例堆成本另用下文的未跟踪 Release 对照。

构建参数 `-DXFONT_SHAPE_CACHE_SLOTS=64` 指定槽数，取至少 4 的二次幂。下表使用相同的 28 个场景，全部帧与参考逐字节相同，均有 6,689 次位图加载。[各场调用量](slots.csv) 包含 8 个应用版本。

| 槽数 | 每实例固定空间 | 28 场塑形调用 |
|---:|---:|---:|
| 4 | 928 B | 2,958 |
| 8 | 1,856 B | 2,676 |
| 16 | 3,712 B | 2,360 |
| 32 | 7,424 B | 2,073 |
| 64（默认） | 14,848 B | 1,934 |
| 128 | 29,696 B | 1,922 |

```sh
cmake --build build/web --target xfont-cache-check
build/web/xfont-cache-check build/web/runtime/text-fixtures/app
# 两个目录分别来自变更前后相同运行参数的 samples.py --compact。
python3 integration/aster/cache_compare.py build/before build/after
```

### 网页访问本机字体

`AsterViewConfig.resolve_local_font` 默认为空。宿主按自己的授权范围决定是否设置，回调参数为 `host_fonts_context`、字体名和输出 `AsterFontStream`。只按[完整字体名或 PostScript 名](https://www.w3.org/TR/css-fonts-4/#src-desc)匹配，网页输入不作为文件路径。授权仅作用于当前视图，子框架默认没有该回调。

返回 `ASTER_OK` 即转交一次流的关闭责任。注册失败会立即关闭，成功后在字体卸载或实例销毁时关闭。其余返回值由宿主自行清理。缺失、拒绝、文件无效或超过字体大小限制时继续尝试声明的来源。字体只在需要时打开，仍遵循 `unicode-range`。验证可运行 `xfont-local-check build/web/runtime/text-fixtures/app`。

若宿主使用系统字体服务，配置 `-DXFONT_SYSTEM=ON` 并链接 `xfont_aster_system`。在宿主的回调中先核对允许使用的名称，再调用 [xf_aster_system_stream](xfont_aster_system.h)。该选项不会自动安装回调。打开大型系统字体集合时，`font_sfnt_bytes` 覆盖整个集合文件。可用 `xfont-local-check build/web/runtime/text-fixtures/app "Menlo Bold" 1` 测试安装字体的名称与集合索引。

### Web 字体的内存

内存中的 WOFF 和 WOFF2 输入只借用到注册结束。FreeType 生成独立 SFNT 流后，Aster 立即放弃压缩输入。普通 TTF、OTF 内存注册保留自有副本，路径和宿主流仍可按页读取。

`AsterViewConfig.font_download_bytes` 控制传输大小，`font_sfnt_bytes` 控制每份解码后字体，默认 64 MiB。显式注册可用 `AsterFontOptions.max_sfnt_bytes`，零值沿用实例预算。遇到超限文件，注册返回 `ASTER_DENIED`，网页继续尝试下一个来源。容器头检查与解码后检查不能替代完整的字体净化或进程隔离，解压工作区仍消耗实例内存。

在 macOS arm64、Aster FreeType 2.15 和相同分配器上运行 [source_test.c](source_test.c)。两种输入均来自同一份 Noto Sans，比较注册过程的堆增量，不计调用方原始字节和首次绘制。下方命令采用 fontTools 4.68.0 和 Brotli 1.2.1 的默认编码。

| WOFF2 编码 | 文件字节 | 原版打开峰值 | XFont 打开峰值 | 原版常驻 | XFont 常驻 |
|---|---:|---:|---:|---:|---:|
| 默认 | 194,236 | 2,403,651 | 2,015,330 | 774,906 | 580,630 |
| Brotli 质量 7 | 214,612 | 2,272,496 | 1,843,420 | 795,282 | 580,630 |

两组常驻分配相同，较小的文件在打开时多用 171,910 字节。设备预算应分别核算下载、解码工作区和驻留成本。

```sh
python3 tests/make_fonts.py build/fixtures --latin build/web/runtime/text-fixtures/app/NotoSans-Regular.ttf
cmake --build build/web --target xfont-source-check
build/web/xfont-source-check build/fixtures/latin.woff2
```

### 延迟加载与重排

浏览器补丁让 XJS 宿主在等待网络时保持 `document.fonts.ready` 的 Promise 和完成回调有效，并沿用 Aster 在完成、替换和关闭时释放引用的路径。这只适用于当前返回未固定值的 XJS 兼容接口。QuickJS 原生路径不增加引用。取得字体后，Aster 负责触发重排，XFont 的排版缓存跟随字体变化失效。

启用 Cairo、网络和 WOFF2，编译 `aster_view_demo` 和 `aster_text_fixtures`。在装有 Pillow 的 Python 下执行以下命令。测试只使用本机回环地址。

```sh
python3 integration/aster/loading.py "$ASTER" build/web --output build/loading
```

在同一台 macOS arm64 主机分别运行 XJS 和 QuickJS，TTF、先查询布局、两种 WOFF2 和动态注册共五条路径都通过。测试字串 `home` 的宽度从 130.671875 px 变为 48 px，最终图像与原始字体逐像素相同。动态注册还比较 Canvas，加载失败后验证 ready 仍会完成。

[下拉框回归测试](patches/font-display.patch) 在同一主题下对照完整画面。等待时与空控件一致，放行一次网络请求后与本地 TTF 参考一致，标签区域有 152 个像素发生变化。XJS 和 QuickJS 各自用目录、ASTP 两种挂载运行 `ctest --test-dir build/web -R '^aster_font_display_cairo_' --output-on-failure` 均通过，包括每次 584 或 582 个分配位置的失败恢复与 100 次挂起销毁。该检查只改动测试副本。独立的 [WOFF2 浏览器检查](loading.py) 还确认加载结果与后备字体相差 496 个像素。

## 构建

在 XFont 目录执行。提前准备好 Aster 依赖、XJS 的同版本 libxjs.a、Python 3、`hb-subset` 和 `hb-shape`。安装 FFmpeg 后还会导出 PNG。变量 `ASTER`、`XJS`、`ROMAN`、`SAMPLES` 分别指向四个项目的根目录，使用绝对路径。宿主对照使用 Unix Makefiles、macOS arm64、Release，图形后端选 Roman。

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
# 使用浏览器源码树时额外运行。合成样本使用 fontTools。
python3 tests/make_fonts.py build/fixtures
python3 integration/aster/browser.py build/web/xf-drivers/xfont build/web/runtime/text-fixtures/app \
  --fixtures build/fixtures
python3 integration/aster/samples.py --apps "$SAMPLES/apps" \
  --control build/web/xf-drivers/control --xfont build/web/xf-drivers/xfont \
  --fonts build/web/runtime/text-fixtures/app --out build/release --compact
```

产品构建关闭 `XFONT_AUDIT`。它只为测试记录塑形次数、缺字码位和位图加载。测试驱动使用实际引擎与页面，双方在每个宿主循环推进相同的 50 ms，防止转场或动效造成随机像素差异。对照程序优先链接 Aster 原始 layout.c 和 raster.c。每次从初始页面重放一次点击，到第 12 帧读取最终画面，要求切页后发生新的塑形。首屏只取第 1 帧。时间固定的驱动不用于性能计时。

测试浏览器集成的全部差异时，另用同一 XJS、Roman 和编译选项构建未经处理的 Aster，省略 `CMAKE_PROJECT_Aster_INCLUDE` 和 `XFONT_AUDIT`，再对该构建运行 `drivers.py`，将其 `xf-drivers/control` 传给 `samples.py --control`。`browser.py` 以本地 Noto 字体复测 195 px 容器内的换行、连字、同页不同样式、非法值、继承与日文控件的实际字形编号。

## 应用字体打包

`--compact` 将可运行的应用副本保存在输出目录的 `apps/` 下。重复执行时选新的输出目录。去掉该选项可对照两边均用全量字体的结果。也可只生成一个应用，无需编译对照程序。

```sh
python3 integration/aster/assets.py "$SAMPLES/apps/coffee-machine/dist/react" \
  build/coffee --fonts build/web/runtime/text-fixtures/app --compact --symbols '−'
build/web/runtime/aster_view_demo --app "$PWD/build/coffee" --backend roman \
  --viewport 1280x720 --budget-mib unlimited --headless --frames 1 --dump build/coffee.argb
```

[打包器](assets.py) 收集源码、文本资源、常见转义和 HTML 实体中的码位，保留基本 ASCII、OpenType 布局特性及字体名称记录。仅裁剪应用根目录中的 NotoSans-Regular.ttf 和 NotoSansCJKsc-Regular.otf。Instrument Serif、阿拉伯文字体和其他资源原样保留。对静态扫描无法覆盖的订单、曲目等已知内容，用 `--extra strings.txt` 追加 UTF-8 文本，可重复指定。对自由输入、在线内容等开放字集，保留完整字体或提供相应的回退字体。脚本不会自动发现任意缺字。

原配字体缺咖啡机的 U+2212 和特效页的 U+2190、U+2192。两边都从 Noto Sans CJK SC 补齐这些符号，分别增加 3,584 B 和 3,704 B。Aster 注册资源字体后会停用内置拉丁字体，因此特效页还配了 40,800 B 的拉丁子集。脚本同时保留字体许可，原 H5、样式与脚本未改动。

## 实测范围

[28 组逐页结果](results.csv)对应 Aster fe9dab9、Roman cd5c7b0、XJS d70c3d2、sampleApps 613af97 附近的本地开发树。对照与实验从同一份工作树构建，固定相同的 XJS 静态库和 Roman 对象。原版 Aster 使用完整字体，XFont 使用裁剪后的字体。合计 1,934 次塑形、6,689 次字形栅格化，无编号 0 的缺字。28 对输出的全部 ARGB 字节相同。

| 应用 | 覆盖 |
|---|---|
| coffee-machine | React 与 Vue 的菜单、调制、用户、豆仓、保养 |
| chinese-kiosk | React 与 Vue 的首页、点餐、套餐、购物篮、会员 |
| music-player | React 与 Vue 的播放、曲库、收藏，以及 React HD 首页 |
| effects-showcase | 特效首页和左右箭头 |

无页面文字的 ai-pet 未计入。下表只统计应用内的字体文件，完整与裁剪两列均含补字。完整数据见 [字体资源](sizes.csv) 和 [逐页堆峰值](heap.csv)。堆峰值取自 Aster 的 `heap_peak`，包含整个实例，受资源路径长度等因素影响，不含外部分配的画布。

| 应用 | 完整字体 | 裁剪字体 | 资源降幅 | 首屏堆峰值减少 |
|---|---:|---:|---:|---:|
| 中文点餐 React | 17,184,960 B | 555,584 B | 96.8% | 1,008 KiB |
| 中文点餐 Vue | 17,184,960 B | 551,084 B | 96.8% | 1,009 KiB |
| 咖啡机 React | 714,396 B | 189,584 B | 73.5% | 103 KiB |
| 咖啡机 Vue | 714,396 B | 186,512 B | 73.9% | 105 KiB |

播放器和特效页没有可继续裁剪的目标字体。上表的堆差包含适配层和资源差异。

逐字节对照中 240 × 280 使用 8 MiB 实例预算，720p 与 1080p 使用桌面 unlimited。另见下文的 [16 MiB 离线复测](#16-mib-离线复测)。所有数据均为宿主机测试。

另在 Cairo 与 Roman 同编译的配置中验证 Cairo 文字覆盖、链接、故障恢复、样式段、布局缓存、行内边缘、目录与包加载、光标、重绘和文本装饰。仅开启 Roman 时，Aster 原有故障恢复用例只尝试 Cairo 和 ThorVG。字幕 API 的索引权限由脚本引擎处理。复测时 QuickJS 的 3 项字幕测试通过，XJS 需另行支持宿主对象的自有属性描述符，才能在 `Reflect.set` 中识别只读字幕索引。该引擎修改独立于 XFont。

### 同字库的 Release 对照

为单独测量接入成本，原版和接入版都读取上面同一份裁剪后应用。两边都关闭 `XFONT_AUDIT` 和 `XFONT_SYSTEM`，启用 Roman、Cairo、`-O3` 和链接裁切。每组只与同一 JS 引擎的未接入宿主比较。两组各 28 场都与跟踪版的每个 ARGB 字节一致，关闭页面后只留下宿主实例。下表的差值为接入版减原版，宿主为 macOS arm64。

| 配置 | Mach-O 的 `__text` 增量 | `strip -S -x` 后文件 | 实例堆峰值差范围 | 峰值差中位数 |
|---|---:|---:|---:|---:|
| [XJS，彩色，64 槽](release.csv) | +31,196 B | 8,402,024 → 8,437,976 B | −9,904 到 −1,744 B | −9,488 B |
| [QuickJS，灰度，8 槽](release-quickjs.csv) | +22,812 B | 8,270,408 → 8,305,464 B | −30,840 到 +11,008 B | −18,384 B |

以相同参数分别构建原版及接入版，使用各自的源目录和构建目录。下面的 `build/release` 是前文 `samples.py --compact` 已通过的跟踪结果。若 Roman 正在同步开发，可给两次 `drivers.py` 传同一 `--roman-object /path/to/roman.c.o`。加 `--host` 同时保留原始时钟的 `xf-drivers/host` 供测量二进制。

```sh
python3 integration/aster/drivers.py "$ORIGINAL" build/original --host
python3 integration/aster/drivers.py "$ASTER" build/product --host
python3 integration/aster/release.py build/original/xf-drivers/xfont \
  build/product/xf-drivers/xfont build/release > build/product.csv
```

### Canvas 回收

[回收修订](patches/canvas-collect.patch) 让 XJS 在显式 GC 缩小空闲池时实际交还旧块。Aster 的普通 `aster_reallocate` 对缩小请求会保留原块。用 1,024 个色标的渐变复测，原路径把数组池从 16 KiB 扩为 64 KiB，回收后仍多占 48 KiB。适配层申请小块、复制有效部分、释放原块。两块共存时仍计入预算，申请失败保留原块并报告缩容失败。

默认使用[事件循环测试](patches/canvas-events.patch)区分 Canvas 资源和脚本编译开销。每个操作注册一次事件处理函数，逐轮派发，要求处理函数执行到最后，逐字节核对回收后的存活量和节点数。QuickJS 在第二次调用时安装属性缓存，因此注册期间空调用两次，第一次真正的 Canvas 操作仍计入检查。

用目录和 ASTP 运行生命周期测试，XJS 与 QuickJS 的文字、控件、两种挂载各 4 项均通过。故意让指标对象跨轮次存活时，节点检查失败。取消处理函数时，派发完成检查失败。

### 复测脚本引擎

若要同时验证重复编译的成本，在准备独立源码树时加 `--keep-canvas-tests`。这个选项只跳过事件循环测试补丁，保留原始 `canvas_web_test.c` 和 `canvas_text_lifecycle_test.c`。仍然应用运行时的内存回收修订。请将 `ASTER_ORIGINAL` 指向 Aster 原始工作树。

```sh
python3 integration/aster/prepare.py "$ASTER_ORIGINAL" build/aster-eval --keep-canvas-tests
export ASTER="$PWD/build/aster-eval"
# 按上文配置独立的 build/eval 构建目录，开启 Cairo 并指定待测脚本引擎。
cmake --build build/eval --target aster_text_fixtures aster_canvas_web_test aster_canvas_text_lifecycle_test
ctest --test-dir build/eval -R '^aster_canvas_(web|text_lifecycle(_package)?)_cairo$' --output-on-failure
```

原始测试每轮都编译同一段源码。在未回收临时脚本的 XJS 开发版上，文字循环每次增加 16 个属性缓存项，macOS arm64 合计 384 B，存活对象数和节点数不变。加入独立的 XJS 临时脚本回收修订后，目录和 ASTP 下的文字与 Canvas 循环各通过 100 轮。该修订属于 XJS，`prepare.py` 不修改脚本引擎。

### 分配失败与恢复

[XJS 分配修订](patches/canvas-pressure.patch) 仅在请求未超出实例预算、平台拒绝分配且视图允许清理时，清理空闲缓存并重试一次该次分配。不会重放脚本。临时拒绝后成功的请求计入分配尝试，保留正常的脚本错误分类。普通 Aster 分配与 QuickJS 仍然沿用原有失败策略。

当 XJS 已进入不可恢复的内存不足状态，求值、事件派发和微任务检查返回 `ASTER_NOMEM`。宿主应销毁脚本实例，需要时再重建。适配层读取 XJS 兼容层的上下文及 `xjs_stats`，编译时要使用同一版本的头文件和静态库。

在打开 Cairo 和网络的浏览器构建上，XJS 原生故障注入通过字体状态 479 处、度量 71 处、填充 91 处和渐变描边 103 处。[独立压力测试](pressure_test.c) 在脚本计数器增加后拒绝指定大小的数组分配，验证执行次数、普通异常、连续失败、硬预算和在同一文档重建脚本。目录和 ASTP 都检查了最终释放的块数和字节数。

```sh
# XJS 构建
cmake --build build/web --target xfont-pressure-check
build/web/xfont-pressure-check build/web/runtime/text-fixtures/app
build/web/xfont-pressure-check build/web/runtime/text-fixtures/app.astp

# 两个 JS 引擎分别构建下面的目标
cmake --build build/web --target aster_canvas_web_test aster_canvas_text_lifecycle_test \
  aster_canvas_text_fault_test aster_font_display_test
ctest --test-dir build/web -R '^aster_(canvas_text_|font_display_cairo_)' --output-on-failure
```

2026-12-29 在 macOS arm64 的独立 Release 构建中，XJS 和 QuickJS 分别通过 35 项字体、文字、Canvas 与网络字体测试。两套引擎各自复放 28 个场景，固定与参考相同的 Roman 对象后，全部帧逐字节一致，关页后只保留宿主实例。上文的二进制和堆数据取自回收修订前的构建。

### 16 MiB 离线复测

在内存紧张时，分配器会请求视图清理缓存。此前该操作可能在绘制中释放仍在使用的合成器状态，导致 QuickJS 咖啡机 Vue 的 4 个切页进程异常退出。[合成器修订](patches/compositor-pressure.patch) 保留绘制中的图层，允许回收闲置图片和文本缓存。当一帧只建好部分图层时，先交还这些图层的内存再回退到单目标绘制。原生图层测试在模态框打开后触发预算拒绝，核对当前帧的图层和下一帧的复用结果。

```sh
cmake --build build/web --target aster_view_compositor_test aster_view_layer_compositor_test
ctest --test-dir build/web -R '^aster_view_(layer_)?compositor_cairo$' --output-on-failure
python3 integration/aster/budget.py build/web/xf-drivers/xfont build/release --audit \
  --control build/web/xf-drivers/control
```

[复测脚本](budget.py) 使用 `samples.py --compact` 的输出和固定时钟驱动。默认仅对子进程指定 `--deny-network` 和 `ASTER_IMAGE_INITIAL_MAX_DIM=25`。Aster 先按小尺寸解码本地 JPEG，绘制时按需求加载更大图像。使用 `--jpeg default` 可清除子进程继承的尺寸设置，测量宿主默认策略。

追加 `--reserved 1048576` 可在 16 MiB 实例上限内留出 1 MiB。两条路径都要报告相同的预留字节数，实际堆峰值不得超过余下的 15 MiB。输出增加 `reserved` 和 `remaining` 两列，后者是扣除预留量与 XFont 路径堆峰值后剩余的字节数。仅改变预留量就会改变缓存回收时机。不要用一次运行的剩余量推断可用预算。

- `--control` 比较同一份裁剪应用在相同预算和解码设置下的原生文字路径及 XFont 路径。两份 ARGB 帧须逐字节一致，双方关页后都只能保留宿主实例。
- `different_bytes` 记录相对原画质参考的实际差异。`--audit` 另将字体编号、字形编号、字号、粗体状态、位图宽高逐场去重后与原画质记录比较。重复栅格化同一个字形不影响结果。使用同一份字体、同版本的跟踪构建和完整场景日志，非跟踪构建省略 `--audit`。

macOS arm64 的 XJS 和 QuickJS 构建各有 21 / 21 帧通过同预算逐字节对照。保留 Aster 原始 Canvas 循环的 XJS 构建通过 42 项定向测试。这个构建在 21 个场景中累计核对 6,002 条去重记录，新增、丢失和缺字均为 0。其中 18 帧相对原画质存在差异。

关页后均只剩宿主实例。默认图片加载策略下，macOS 上的中文点餐 React 菜单会超过 16 MiB。这个数字限制实例堆，另有 3,686,400 字节的外部画布。照片解码尺寸和合成方式会改变像素，脚本逐场输出实际差异。需要核对原画质时请使用上面的 `release.py`。

### ARMv7 Linux

使用 Unix Makefiles 和交叉工具链时，`drivers.py` 从对应目标的编译规则读取 C 编译器、目标架构和 sysroot。宿主工具与目标程序分别使用 `ASTER_XJS_HOST_LIB` 和 `ASTER_XJS_TARGET_LIB`。离线构建可同时开启 `WOFF2_ENABLE`、关闭 `HTTP_ENABLE`，内置 FreeType 会直接链接 Brotli 解码器。交叉编译出的程序需在目标平台或模拟器中执行。

2026-12-29 在 QEMU Cortex-A7 上复测 ARM hard-float、glibc 2.28、XJS、Roman NEON 的 Release 跟踪构建。网络、Cairo、COLR v1 和 OpenType SVG 关闭。WOFF2 输入及释放、缓存隔离、分配失败和 CSS `local()` 均通过。原画质 28 帧和同架构的原生文字路径逐字节一致，1,934 次塑形、6,656 次栅格化，缺字 0。仿真只核对功能与实例分配，不用于估算板端帧率或进程内存。

下表固定 720p、16 MiB 实例上限。预留量通过 Aster 的 `--reserved` 从上限扣除。两条路径使用相同的裁剪字体。最后一列将成功绘制的帧与同架构原画质帧比较。

| 预留 | JPEG 初始边长上限 | 同预算两条路径一致 | 成功帧最高实例堆 | 与原画质一致 |
|---|---|---:|---:|---:|
| 0 | 默认 512 px | 21 / 21 | 16,777,200 B | 6 |
| 0 | 25 px | 21 / 21 | 16,777,200 B | 2 |
| 1 MiB | 默认 512 px | 13 / 21 | 15,546,507 B | 1 |
| 1 MiB | 25 px | 21 / 21 | 15,728,227 B | 2 |

预留 1 MiB 且使用默认 JPEG 设置时，两条路径都在中文点餐 React、Vue 的 8 个切页场景报告内存不足。其余三组各保留了原画质的 6,002 条字形记录。实例堆峰值会随缓存回收时机变化，接近上限时应以预留后的实际复测结果判断可用余量。

### ARMv7 发布版对照

[70 组测量](release-armv7.csv)固定同一份裁剪应用、XJS、Roman 和交叉工具链，关闭字形跟踪。三种构建分别是原始 Aster、仅换入[合成器修订](patches/compositor-pressure.patch)两个编译单元的 Aster、完整浏览器接入。三者都补齐了离线 WOFF2 所需的静态链接依赖。CSV 中的 `matches_reference` 在同一个场景和预算下对比完整接入跟踪版的整帧，未完成的帧留空。

原画质 28 帧在三个版本中逐字节一致。完整接入版比原始 Aster 的实例堆峰值少 1,796 至 9,956 B，保留量少 9,516 至 9,956 B。两者均使用同一份字体，这个差额不包含字体裁剪的收益。使用正常时钟的 `aster_view_demo` 去除符号后从 7,029,052 B 增到 7,057,724 B，增加 28 KiB。这个差额覆盖整个浏览器接入和运行时修订。

| 720p 可用堆与 JPEG 初始上限 | 原始 Aster 完成 | 仅修合成器完成 | 完整接入完成 |
|---|---:|---:|---:|
| 16 MiB，默认 512 px | 17 / 21 | 21 / 21 | 21 / 21 |
| 15 MiB，25 px | 11 / 21 | 21 / 21 | 21 / 21 |

第一组原始 Aster 在咖啡机 React 的 4 个切页异常退出，第二组在中文点餐的 10 个场景异常退出。只修合成器就能完成这两组。原始 Aster 的失败场景和同一接入版本内切换文字路径的对照分开记录。

仅修合成器与完整接入的 42 组低内存帧中，有一帧相差 351 个像素。它是 16 MiB 默认 JPEG 的咖啡机 React 豆仓页。完整接入版在原画质下少占用 9,748 B，为它额外预留同等字节后，两者的受限帧再次逐字节一致。复测 10 组预留量时，字形记录集合始终相同。
