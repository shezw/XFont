#!/usr/bin/env python3
# XFont | X F O N T | 2026-12-29
# @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
"""Check actual Aster glyphs and line breaks with local, deterministic web fonts."""
import argparse
import re
import shutil
import subprocess
import tempfile
from collections import Counter
from struct import iter_unpack
from pathlib import Path

WIDTH = 560
HEIGHT = 236
LATIN = "NotoSans-Regular.ttf"
CJK = "NotoSansCJKsc-Regular.otf"


def check(test, message):
    if not test:
        raise RuntimeError(message)


def run(driver, fonts, work, fixtures=None, variable_cjk=None, color=True, colrv1=False, otsvg=False):
    app = work / "app"
    app.mkdir()
    for name in (LATIN, CJK):
        shutil.copyfile(fonts/name, app/name)

    def render(name, body, style="", language="en", extra="", missing=False, frames=1):
        source = f"""<!doctype html><html lang="{language}"><meta charset="utf-8">
<style>
@font-face{{font-family:Latin;src:url('{LATIN}')}}
@font-face{{font-family:Han;src:url('{CJK}')}}
html,body,input,textarea{{color:black;background:white;margin:0;padding:0;border:0;
    font-family:Latin,Han;font-size:48px;line-height:72px}}
input,textarea{{width:420px;height:82px}}
.sample{{width:195px;{style}}}
{extra}
</style><body>{body}</body></html>"""
        (app/"index.html").write_text(source, encoding="utf-8")
        target = work/(name+".argb")
        proc = subprocess.run([driver, "--app", app, "--backend", "roman", "--headless",
                               "--frames", str(frames), "--budget-mib", "unlimited", "--viewport",
                               f"{WIDTH}x{HEIGHT}", "--dump", target], cwd=work,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True, timeout=20, errors="replace")
        log = proc.stdout
        (work/(name+".log")).write_text(log)
        check(proc.returncode == 0 and "status=ok exceptions=0" in log, name+" failed: "+log[-420:])
        ids = [int(v) for v in re.findall(r"xf-glyph \d+ (\d+)", log)]
        check(ids and ("xf-missing" in log)==missing and (missing or 0 not in ids),
              name+" unexpected coverage or missing tracing\n"+log[-560:])
        data = target.read_bytes()
        check(len(data) == WIDTH*HEIGHT*4, name+" truncated frame")
        return data, ids

    def lines(data):
        return sum(min(data[start:start+WIDTH*72*4:4]) < 160
                   for start in range(0, 3*WIDTH*72*4, WIDTH*72*4))

    label = '<div class="sample">AV office</div>'
    default, glyphs = render("default", label)
    check(len(glyphs)==7 and lines(default)==1, "default kerning/ffi ligature")
    off, _ = render("kern-off", label, "font-kerning:none")
    check(lines(off)==2, "195 px must wrap with kerning disabled")
    for name, css in [("explicit", "font-feature-settings:'kern' 0"),
                      ("override", "font-kerning:normal;font-feature-settings:'kern' off"),
                      ("last", "font-feature-settings:'kern' 1,'kern' 0")]:
        check(render(name,label,css)[0]==off, name+" failed")
    for name, css in [("enable", "font-kerning:none;font-feature-settings:'kern' on"),
                      ("bad-tag", "font-feature-settings:'kern ' 0"),
                      ("bad-int", "font-feature-settings:'kern' -1"),
                      ("bad-tail", "font-feature-settings:'kern' 0,"),
                      ("bad-variant", "font-variant-ligatures:common-ligatures no-common-ligatures")]:
        check(render(name,label,css)[0]==default, name+" changed default shaping")
    by_css, separate = render("no-liga", label, "font-variant-ligatures:no-common-ligatures")
    check(len(separate)==8 and by_css!=default, "disabled ligatures still form ffi")
    check(render("liga-tag",label,"font-feature-settings:'liga' off")[0]==by_css,
          "low and high level ligature switches disagree")
    check(render("inherited", '<section style="font-kerning:none">'+label+'</section>')[0]==off,
          "font-kerning did not inherit")
    check(render("font-reset",label,"font-kerning:none;font:48px/72px Latin,Han")[0]==default,
          "font shorthand did not reset kerning")
    synthetic = render("fake-bold",label,"font-weight:bold")[0]
    plain = render("no-fake",'<section style="font-synthesis-weight:none">'+label+'</section>',
                   "font:bold 48px/72px Latin,Han")[0]
    check(synthetic!=default and plain==default, "synthetic weight policy or inheritance")
    mixed, _ = render("mixed", label+label, extra=".sample + .sample{font-kerning:none}")
    stride = WIDTH*72*4
    check(mixed[:stride]==default[:stride] and mixed[stride:3*stride]==off[:2*stride],
          "same text across differently styled blocks reused stale advances")
    print("OpenType and wrapping passed")
    text = "骨直返令春"
    _, jp = render("ja", '<div lang="ja">'+text+'</div>', language="zh-Hans")
    _, cn = render("zh", text, language="zh-Hans")
    check(jp != cn and len(jp)==len(cn)==5, "fixture needs locl variants")
    for kind, html in [("input", f'<input lang="ja" value="{text}">'),
                       ("hint", f'<input lang="ja" placeholder="{text}">'),
                       ("area", f'<section lang="ja"><textarea>{text}</textarea></section>'),
                       ("inline", f'<span lang="ja">{text}</span>')]:
        _, ids = render(kind, html, language="zh-Hans")
        check(ids==jp, f"{kind} expected {jp}, got {ids}")
    print("Locale passed for body, inline, input, placeholder and textarea")
    # The content is absent at packaging time. A compact primary font covers
    # the surrounding UI, a second face supplies only the unseen text.
    address = "张三 深圳市南山区"
    data = ",".join(str(ord(c)) for c in address)
    script = ('<div id="recipient"></div><script>'
              'document.getElementById("recipient").textContent='
              'String.fromCharCode('+data+');</script>')
    original = render("address-full", address, language="zh-Hans",
                      extra="body{font-family:Han}")[0]
    # The Aster demo registers the native Noto file by name, too. Replace it
    # to prevent an implicit full font from making the negative control pass.
    (app/CJK).rename(app/"fallback.otf")
    subprocess.run(["hb-subset", fonts/CJK, "--text=三 市区", "--retain-gids",
                    "--output-file="+str(app/CJK)], check=True)
    primary = "@font-face{font-family:Extra;src:url('fallback.otf')}"
    render("address-missing", script, language="zh-Hans", frames=3, missing=True,
           extra="body{font-family:Han}")
    fallback, _ = render("address-fallback", script, language="zh-Hans", frames=3,
                         extra=primary+"body{font-family:Han,Extra}")
    check(fallback==original, "dynamic address differed from full CJK")
    check(len(set(re.findall(r"xf-glyph (\d+)", (work/"address-fallback.log").read_text())))==2,
          "expected glyphs from both the primary and the fallback face")
    print("Dynamic CJK passed with a subset followed by an explicit fallback")
    if fixtures:
        for file in ("base.ttf", "full.ttf"):
            shutil.copyfile(fixtures/file, app/file)
        faces = ("@font-face{font-family:A;src:url('base.ttf')}"
                 "@font-face{font-family:B;src:url('full.ttf')}")
        for name, value, gid in [("vs", "❤\ufe0f", 10), ("zwj", "👩\u200d💻", 11),
                                 ("flag", "🇨🇳", 12), ("accent", "e\u0301", 9)]:
            control, ids = render(name+"-control", value, extra=faces+"body{font-family:B}")
            check(ids==[gid], f"{name} expected gid {gid}, got {ids}")
            test, ids = render(name+"-fallback", value, extra=faces+"body{font-family:A,B}")
            check(test==control and ids==[gid], f"{name} failed cluster fallback with {ids}")
        print("Variation selectors, joined emoji, flag pairs and canonical equivalence passed")
        def caps(name, css):
            return render("caps-"+name, "e", extra=faces+"body{font-family:B;"+css+"}")

        small, gids = caps("shorthand", "font:small-caps 48px/72px B")
        check(gids==[9] and small==caps("longhand","font-variant-caps:small-caps")[0] and
              small==caps("smcp","font-feature-settings:'smcp' 1")[0], "small caps shaping")
        for bad in ("all-small-caps", "small-caps small-caps", "condensed expanded",
                    "normal normal normal normal small-caps"):
            check(caps("invalid-"+bad.replace(" ","-"), "font:"+bad+" 48px/72px B")[1]==[2],
                  "invalid shorthand accepted: "+bad)
        shutil.copyfile(fixtures/"variable.ttf", app/"variable.ttf")
        variable = ("@font-face{font-family:VF;src:url('variable.ttf')}"
                    "body{font-family:VF;font-size:40px}")

        def vf(name, settings):
            return render("vf-"+name, "eeee", extra=variable+"body{"+settings+"}")[0]

        regular = vf("normal", "font-weight:400")
        thin = vf("thin", "font-weight:100")
        thick = vf("thick", "font-weight:900")
        check(len({regular,thin,thick})==3, "CSS weight not reflected in variable ink")
        check(vf("no-synthesis","font-synthesis-weight:none;font-weight:900")==thick,
              "turning off synthetic weight changed a real weight axis")
        check(vf("explicit", "font-variation-settings:'wght' 900")==thick, "weight axis mismatch")
        check(vf("override", "font-weight:900;font-variation-settings:'wght' 100")==thin,
              "explicit weight must suppress synthetic bold")
        check(vf("order","font-variation-settings:'wght' 900,'wght' 100")==thin, "axis order")
        check(vf("clamp","font-variation-settings:'wght' 1200")==thick, "out-of-range axis")
        check(vf("unknown","font-variation-settings:'XXXX' 1")==regular, "unknown axis")
        check(vf("no-value","font-variation-settings:'wght'")==regular, "missing axis value")
        wide = vf("wide", "font-stretch:125%")
        check(wide!=regular and wide==vf("by-width","font-variation-settings:'wdth' 125") and
              wide==vf("expanded","font-stretch:expanded") and
              wide==vf("width-alias","font-width:expanded") and
              wide==vf("shorthand","font:expanded 40px/72px VF"), "font stretch axis")
        render("font-cssom", """<span id="demo">eeee</span><canvas id="can"></canvas>
<script>
const target=document.getElementById("demo"), style=target.style;
style.font="expanded 400 small-caps italic 40px/72px VF";
const font=style.font, computed=getComputedStyle(target).font;
const check=(ok,msg)=>{if(!ok)throw Error(msg)};
check(font==="italic small-caps 400 expanded 40px / 72px VF",font);
check(computed==="italic small-caps expanded 40px / 72px VF",computed);
check(style.fontWidth==="expanded" && style.fontStretch==="expanded","width alias");
check(style.fontVariantCaps==="small-caps","caps alias");
const width=target.getBoundingClientRect().width;
const ctx=document.getElementById("can").getContext("2d");
ctx.font=font;
check(ctx.font==="italic small-caps expanded 40px VF",ctx.font);
check(ctx.measureText("eeee").width===width && width===120,"DOM and Canvas width");
ctx.font="condensed 40px VF";
check(ctx.measureText("eeee").width===48,"condensed");
ctx.font="condensed expanded 40px VF";
check(ctx.font==="condensed 40px VF","invalid Canvas input");
ctx.font="40px VF";
check(ctx.measureText("eeee").width===80,"reset");
style.fontVariantCaps="all-small-caps";
check(style.font==="","unrepresentable caps");
style.font="40px VF";
style.fontStretch="123%";
check(style.font==="","unrepresentable width");
console.log("xfont-cssom-ok");
</script>""", extra=variable)
        check("xfont-cssom-ok" in (work/"font-cssom.log").read_text(), "CSSOM script did not complete")
        print("Font shorthand, CSSOM, Canvas metrics, width alias and synthetic weight policy passed")
        competing = ("@font-face{font-family:Pair;src:url('base.ttf');font-stretch:normal}"
                     "@font-face{font-family:Pair;src:url('variable.ttf');font-stretch:125%}"
                     "body{font-family:Pair;font-size:40px}")
        normal_pair = render("pair-normal", "eeee", extra=competing)[0]
        pair, _ = render("pair", "<div>eeee</div><div style='font-stretch:125%'>eeee</div>",
                         extra=competing)
        check(normal_pair!=wide and pair[:2*stride]==normal_pair[:stride]+wide[:stride],
              "same-family selection ignored font-stretch")
        units, _ = render("vf-ch", "<div>e</div><div style='font-weight:900'>e</div>",
                          extra=variable+"div{width:2ch;height:72px;background:red;font-weight:100}")
        widths = [sum(v==0 for v in units[row*WIDTH*4:(row+1)*WIDTH*4:4]) for row in (0,72)]
        check(widths==[32,56], f"2ch boxes did not track variable weight: {widths}")
        axes, _ = render("vf-units", "<div>e</div><div>e</div>", extra=variable+
                         "div{width:2ch;height:72px;background:red;font-variation-settings:'wdth' 75}"
                         "div+div{font-variation-settings:'wdth' 125}")
        widths = [sum(v==0 for v in axes[row*WIDTH*4:(row+1)*WIDTH*4:4]) for row in (0,72)]
        check(widths==[24,60], f"2ch boxes did not track explicit axes: {widths}")
        optical_off = vf("off", "font-optical-sizing:none")
        check(optical_off!=regular and optical_off==vf("opsz-default","font-variation-settings:'opsz' 12"),
              "optical sizing opt-out")
        check(regular==vf("opsz-auto","font-variation-settings:'opsz' 40"), "optical sizing auto")
        html = '<div class="thin">eeee</div><div class="heavy">eeee</div><div class="thin">eeee</div>'
        both = variable+".thin{font-weight:100}.heavy{font-weight:900}"
        alternated = render("vf-blocks", html, extra=both)[0]
        check(alternated[:3*stride]==thin[:stride]+thick[:stride]+thin[:stride],
              "cached layout painted with the wrong instance")
        run = render("vf-inline", '<span class="thin">ee</span><span class="heavy">ee</span>'
                     '<span class="thin">ee</span>', extra=both)[0]
        for y in range(72):
            row=y*WIDTH*4
            for start,stop,reference in [(0,32,thin),(32,88,thick),(88,120,thin)]:
                expected=reference[row:row+4*(stop-start)]
                check(run[row+4*start:row+4*stop]==expected, f"variable span {start} row {y}")
        print("Variable weight, width, optical sizing, retained blocks and inline alternation passed")
    if fixtures and color:
        def pixels(data):
            return Counter(v for (v,) in iter_unpack("<I", data))

        formats=("layers", "bitmap", "svg") if otsvg else ("layers", "bitmap")
        for name in formats:
            shutil.copyfile(fixtures/(name+".ttf"),app/(name+".ttf"))
        for px in (40,20,60):
            results=[]
            for name in formats:
                css=("@font-face{font-family:Color;src:url('"+name+".ttf')}"
                     "body{font-family:Color;color:#00af10;font-size:"+str(px)+"px}")
                frame, ids=render(f"{name}-{px}", "❤❤", extra=css)
                counts=pixels(frame)
                area=(px*3//5)**2
                check(ids==[3] and counts[0xffff0000]==counts[0xff7f7fff]==area,
                      f"{name}-{px} unexpected BGRA blend {counts.most_common(5)}, glyphs {ids}")
                results.append(frame)
            check(all(p==results[0] for p in results),f"{formats} metrics or bitmap mismatch at {px}px")
        layered="@font-face{font-family:Color;src:url('layers.ttf')}body{font-family:Color;font-size:40px}"
        frame,_=render("palette-foreground",
                       "<span style='color:#112233'>e</span><span style='color:#cc8800'>e</span>"
                       "<span style='color:#112233'>e</span>",extra=layered)
        counts=pixels(frame)
        check(counts[0xff112233]==576 and counts[0xffcc8800]==288, "foreground layer cached across colors")
        frame,_=render("palette-opacity","❤",extra=layered+"body{color:rgba(0,0,0,0.5)}")
        counts=pixels(frame)
        check(counts[0xffff7f7f]==288 and counts[0xffbfbfff]==288,
              f"opacity applied incorrectly {counts.most_common(4)}")
        print("COLR, CBDT, strike scaling, foreground colors and alpha passed")
        if otsvg:
            css=layered.replace("layers.ttf","svg.ttf")+"body{padding-left:12px}"
            frame,_=render("svg-foreground",
                           "<span style='color:#112233'>e</span><span style='color:#cc8800'>e</span>"
                           "<span style='color:#112233'>e</span>",extra=css)
            ink=pixels(frame)
            check(ink[0xff112233]==1152 and ink[0xffcc8800]==576,
                  f"SVG foreground clipped or reused the wrong ink {ink.most_common(5)}")
            print("OpenType SVG exact COLR/CBDT frame parity, foreground and ink cache passed")
        if colrv1:
            shutil.copyfile(fixtures/"paint.ttf",app/"paint.ttf")
            css=("@font-face{font-family:Paint;src:url('paint.ttf')}"
                 "body{font-family:Paint;font-size:40px;padding-left:12px}")
            frame,ids=render("paint-gradient","❤",extra=css)
            ink=pixels(frame)
            ink.pop(0xffffffff,None)
            check(ids==[3] and len(ink)==24 and set(ink.values())=={24},
                  f"unexpected COLR v1 gradient {ink.most_common(5)}, glyphs {ids}")
            frame,_=render("paint-upright","💻",extra=css)
            ink=[v for (v,) in iter_unpack("<I",frame) if v!=0xffffffff]
            check(len(ink)==24*24 and (ink[0]&255)>230 and (ink[-1]&255)<28,
                  "upward gradient drawn upside down")
            frame,_=render("paint-transform",
                           "<span style='color:#112233'>e</span><span style='color:#cc8800'>e</span>"
                           "<span style='color:#112233'>e</span>",extra=css)
            ink=pixels(frame)
            check(ink[0xff112233]==1152 and ink[0xffcc8800]==576,
                  f"translated COLR v1 glyph clipped or reused the wrong ink {ink.most_common(5)}")
            print("COLR v1 gradient, translated foreground and ink cache passed")
    if variable_cjk:
        shutil.copyfile(variable_cjk, app/"real.ttf")
        family=("@font-face{font-family:Real;src:url('real.ttf');font-weight:100 900}"
                "body{font-family:Real}")
        label="中文排版"
        light=render("real-thin", label, language="zh-Hans", extra=family+"body{font-weight:100}")[0]
        heavy=render("real-heavy", label, language="zh-Hans", extra=family+"body{font-weight:900}")[0]
        alternating=render("real-alternating", f"<div>{label}</div><div style='font-weight:900'>{label}</div>"
                           f"<div>{label}</div>", language="zh-Hans", extra=family+"body{font-weight:100}")[0]
        check(light!=heavy and alternating[:3*stride]==light[:stride]+heavy[:stride]+light[:stride],
              "real CJK variable font weights failed")
        print("Real CJK variation alternation passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("driver", type=Path)
    parser.add_argument("fonts", type=Path)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--fixtures", type=Path, help="directory created by tests/make_fonts.py")
    parser.add_argument("--variable-cjk", type=Path, help="optional NotoSansCJKsc-VF.ttf")
    parser.add_argument("--no-color", action="store_true", help="XFONT_COLOR=OFF build")
    parser.add_argument("--colrv1", action="store_true", help="require XFONT_COLRV1 and paint.ttf")
    parser.add_argument("--otsvg", action="store_true", help="require XFONT_OTSVG and svg.ttf")
    args = parser.parse_args()
    if (args.colrv1 or args.otsvg) and (not args.fixtures or args.no_color):
        parser.error("color options need --fixtures and a color build")
    if args.out:
        args.out.mkdir(parents=True, exist_ok=True)
        run(args.driver.resolve(), args.fonts.resolve(), args.out.resolve(), args.fixtures, args.variable_cjk, not args.no_color, args.colrv1, args.otsvg)
    else:
        with tempfile.TemporaryDirectory() as root:
            run(args.driver.resolve(), args.fonts.resolve(), Path(root), args.fixtures, args.variable_cjk, not args.no_color, args.colrv1, args.otsvg)
