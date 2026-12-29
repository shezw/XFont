#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
root="$PWD"
cx=${CXC:-"$root/../../cxc/build/cxc2"}
if [[ ! -x "$cx" ]]; then cx=$(command -v "${CXC:-cxc}"); fi
runtime=${XFONT_RUNTIME:-"$root/../../cxc0/runtime"}
fonts=${1:?Pass a directory with the Noto fonts listed in README.md}
roman=${ROMAN_ROOT:-"$root/../roman"}
browser=OFF
case "${2:-}" in
    --browser) browser=ON ;;
    "") ;;
    *) echo "Usage: ./verify.sh FONTS [--browser]" >&2; exit 2 ;;
esac
mkdir -p build
colrv1=OFF
otsvg=OFF
if [[ $browser == ON ]]; then
    if [[ -n ${XFONT_TEST_COLRV1:-} ]]; then colrv1=ON; fi
    if [[ -n ${XFONT_TEST_OTSVG:-} ]]; then otsvg=ON; fi
    fixtures="$root/build/check-fonts"
    "${XFONT_TEST_PYTHON:-python3}" tests/make_fonts.py "$fixtures" --latin "$fonts/NotoSans-Regular.ttf"
fi
"$cx" check .
"$cx" check tests/font_test.cx --root src --no-heap
"$cx" check examples/label.cx --root src --no-heap
"$cx" test . --release
"$cx" build . --release
san="-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer"
CX_CC="clang $san" "$cx" test .
for config in host san; do
    flags=""
    if [[ $config == san ]]; then flags="$san"; fi
    out=build/$config
    cmake -S . -B "$out" -DXFONT_TOOLS=ON -DXFONT_BROWSER="$browser" -DCMAKE_BUILD_TYPE=Release \
        -DXFONT_CXC="$cx" -DXFONT_RUNTIME="$runtime" -DCMAKE_C_FLAGS="$flags" \
        -DXFONT_COLRV1="$colrv1" -DXFONT_OTSVG="$otsvg" -DXFONT_ROMAN="$roman"
    cmake --build "$out" --parallel 4
    pack=$out/xfont-pack
    check() {
        local input=$1 lang=$2 face="$fonts/$3" key=$4
        local opts=()
        if [[ $config == host ]]; then opts=(--bench); fi
        "$pack" "$face" 24 "tests/$input.txt" "$out/$lang.xfp" "$lang"
        "$out/xfont-check" "$face" "tests/$input.txt" "$out/$lang.xfp" "$lang" ${opts[@]+"${opts[@]}"}
        build/label "$out/$lang.xfp" "$key" > "$out/$lang-label"
        "$out/xfont-live" "$face" "$key" > "$out/$lang-live"
        cmp "$out/$lang-label" "$out/$lang-live"
        if [[ $config == san ]]; then cmp "$out/$lang.xfp" "build/host/$lang.xfp"; fi
    }
    check latin en NotoSans-Regular.ttf office
    check arabic ar NotoNaskhArabic-Regular.ttf سلام
    check devanagari hi NotoSansDevanagari-Regular.ttf नमस्ते
    check chinese zh NotoSansCJKsc-Regular.otf 正在播放
    if [[ $browser == ON ]]; then
        "$out/xfont-browser-check" "$fonts" "$fixtures"
        "$out/xfont-face-check" "$fixtures" "$fonts" latin.woff2
        if [[ -f "$fonts/AsterIcons-ttf.woff2" ]]; then
            "$out/xfont-face-check" "$fixtures" "$fonts"
        fi
        if [[ $colrv1 == ON ]]; then
            "$out/xfont-color-check" "$fixtures" --noto-colr "$XFONT_TEST_COLRV1"
        fi
        if [[ $otsvg == ON ]]; then
            "$out/xfont-svg-check"
            "$out/xfont-color-check" "$fixtures" --svg "$XFONT_TEST_OTSVG"
        fi
        if [[ $colrv1 == OFF && $otsvg == OFF ]]; then
            "$out/xfont-color-check" "$fixtures"
        fi
        "$out/xfont-edit-check" "$fonts" "$fixtures" "${XFONT_EDIT_ROUNDS:-350}"
        "$out/xfont-browser" "$fonts/NotoSans-Regular.ttf" "$fonts/NotoSansCJKsc-Regular.otf" \
            "$fixtures/variable.ttf" "$fixtures/layers.ttf"
        if [[ -f "$roman/src/roman.cx" ]]; then
            cmake --build "$out" --target xfont-vertical
            "$out/xfont-vertical" "$fonts/NotoSans-Regular.ttf" "$fonts/NotoSansCJKsc-Regular.otf" >"$out/vertical.ppm"
            if [[ $config == san ]]; then cmp build/host/vertical.ppm "$out/vertical.ppm"; fi
        fi
    fi
    for bad in '七' $'\300\200'; do
        printf '%s\n' "$bad" > "$out/bad.txt"
        if "$pack" "$fonts/NotoSans-Regular.ttf" 16 "$out/bad.txt" "$out/bad.xfp" 2>"$out/rejection"; then
            echo "Accepted unsupported input" >&2
            exit 1
        fi
        grep -Eq 'missing or unsupported glyph|invalid UTF-8' "$out/rejection"
    done
done
pack=build/host/xfont-pack
"$pack" "$fonts/NotoSans-Regular.ttf" 24 examples/labels.txt build/ui.xfp und '0123456789:.'
clang --target=armv7em-none-eabihf -mcpu=cortex-m4 -std=c11 -Oz -fstack-usage \
    -ffreestanding -fno-stack-protector -DCX_FREESTANDING -I"$runtime" -Ibuild/host \
    -c c/xfont.c -o build/m4.o
(if command -v xcrun >/dev/null; then PATH="$(dirname "$(xcrun --find llvm-size)"):$PATH"; fi
llvm-size -A build/m4.o
llvm-nm -u build/m4.o)
if [[ -f "$roman/src/roman.cx" ]]; then
    "$pack" "$fonts/NotoSans-Regular.ttf" 18 examples/captions.txt build/captions.xfp en '0123456789:'
    "$pack" "$fonts/NotoSans-Regular.ttf" 52 examples/latin.txt build/latin.xfp en
    "$pack" "$fonts/NotoNaskhArabic-Regular.ttf" 52 tests/arabic.txt build/arabic.xfp ar
    "$pack" "$fonts/NotoSansDevanagari-Regular.ttf" 52 tests/devanagari.txt build/devanagari.xfp hi
    "$pack" "$fonts/NotoSansCJKsc-Regular.otf" 52 tests/chinese.txt build/chinese.xfp zh
    "$cx" build examples/specimen.cx --root src -M "$roman/src" --no-heap --release \
        -Wno-parentheses-equality -o build/specimen
    build/specimen build/{captions,latin,arabic,devanagari,chinese}.xfp >build/specimen.ppm
    if command -v ffmpeg >/dev/null; then
        ffmpeg -loglevel error -y -i build/specimen.ppm -frames:v 1 build/specimen.png
        if [[ $browser == ON ]]; then
            ffmpeg -loglevel error -y -i build/host/vertical.ppm -frames:v 1 build/vertical.png
        fi
    fi
fi
