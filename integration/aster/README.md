# Aster 中的 XFont

[接入脚本](XFont.cmake)复用 Aster 的字体对象、分配器、字体回退、ICU 双向排版和缓存。XFont 的 [实时后端](../../c/xfont_hb.c) 接收完整行的 UTF-32 上下文及需要塑形的范围，保留文字系统、语言、方向、首尾标志和按码点编号的簇。FreeType 按 Aster 传入的 26.6 字号及合成字重栅格化。绘制仍由 Aster 所选图形后端完成。该路径链接 Aster 自带的 HarfBuzz 和 FreeType，适用于动态文本。

CMake 在构建目录生成 layout.c、raster.c 的适配副本，保留上游文件。适配依赖 Aster 内部接口，遇到不识别的源码版本会停止配置。只使用预排版资产的设备可独立链接 [CX 读取器](../../src/xfont.cx)。

## 构建

在 XFont 目录执行。提前准备好 Aster 依赖和 XJS 的同版本 libxjs.a。宿主对照使用 Unix Makefiles、macOS arm64、Release，图形后端选 Roman。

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
python3 integration/aster/samples.py --apps "$SAMPLES/apps" \
  --control build/web/xf-drivers/control --xfont build/web/xf-drivers/xfont \
  --fonts build/web/runtime/text-fixtures/app --out build/samples
```

产品构建关闭 `XFONT_AUDIT`。它只为测试记录塑形次数、缺字码位和位图加载。测试驱动使用实际引擎与页面，双方在每个宿主循环推进相同的 50 ms，防止转场或动效造成随机像素差异。对照程序优先链接 Aster 原始 layout.c 和 raster.c。每次从初始页面重放一次点击，到第 12 帧读取最终画面，要求切页后发生新的塑形。首屏只取第 1 帧。时间固定的驱动不用于性能计时。

## 实测范围

[28 组逐页结果](results.csv)对应 Aster fe9dab9、Roman cd5c7b0、XJS d70c3d2、sampleApps 613af97 附近的本地开发树。对照与实验在同一份工作树构建。两侧均使用相同的应用和字体资源。合计 2,706 次塑形、6,689 次字形栅格化，无编号 0 的缺字。28 对输出的全部 ARGB 字节相同。

| 应用 | 覆盖 |
|---|---|
| coffee-machine | React 与 Vue 的菜单、调制、用户、豆仓、保养 |
| chinese-kiosk | React 与 Vue 的首页、点餐、套餐、购物篮、会员 |
| music-player | React 与 Vue 的播放、曲库、收藏，以及 React HD 首页 |
| effects-showcase | 特效首页和左右箭头 |

示例源包有两个覆盖缺口。咖啡机的 U+2212 以及特效页的 U+2190、U+2192 在原配字体中缺失。测试用 hb-subset 从 Noto Sans CJK SC 按码位生成 1,912 B 和 2,032 B 的补充字体。Aster 注册资源字体后会停用内置拉丁字体，因此特效页还配了 24,448 B 的拉丁子集。脚本只在临时副本中新增字体和许可，原 H5、样式与脚本未改动。无页面文字的 ai-pet 未计入。

240 × 280 使用 8 MiB 实例预算，720p 与 1080p 使用桌面 unlimited。原始 720p XJS 应用试跑时中文点餐在 16 MiB 返回内存不足，咖啡机在同预算进程异常退出。当前验证覆盖上述字形和画面，未验证这些大屏页面在 16 MiB 或实板上的运行。

另在 Cairo 与 Roman 同编译的配置中验证 Cairo 文字覆盖、链接、故障恢复、样式段、布局缓存、行内边缘、目录与包加载、光标、重绘和文本装饰。仅开启 Roman 时，Aster 原有故障恢复用例只尝试 Cairo 和 ThorVG。
