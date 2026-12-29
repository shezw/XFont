#!/usr/bin/env python3
# XFont | X F O N T | 2026-12-29
# @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
"""Check actual Aster glyphs and line breaks with local, deterministic web fonts."""
import argparse
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

WIDTH = 560
HEIGHT = 236
LATIN = "NotoSans-Regular.ttf"
CJK = "NotoSansCJKsc-Regular.otf"


def check(test, message):
    if not test:
        raise RuntimeError(message)


def run(driver, fonts, work):
    app = work / "app"
    app.mkdir()
    for name in (LATIN, CJK):
        shutil.copyfile(fonts/name, app/name)

    def render(name, body, style="", language="en", extra=""):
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
                               "--frames", "1", "--budget-mib", "unlimited", "--viewport",
                               f"{WIDTH}x{HEIGHT}", "--dump", target], cwd=work,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True, timeout=20, errors="replace")
        log = proc.stdout
        (work/(name+".log")).write_text(log)
        check(proc.returncode == 0 and "status=ok exceptions=0" in log, name+" failed: "+log[-420:])
        ids = [int(v) for v in re.findall(r"xf-glyph \d+ (\d+)", log)]
        check(ids and 0 not in ids and "xf-missing" not in log, name+" missing glyphs or tracing")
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


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("driver", type=Path)
    parser.add_argument("fonts", type=Path)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    if args.out:
        args.out.mkdir(parents=True, exist_ok=True)
        run(args.driver.resolve(), args.fonts.resolve(), args.out.resolve())
    else:
        with tempfile.TemporaryDirectory() as root:
            run(args.driver.resolve(), args.fonts.resolve(), Path(root))
