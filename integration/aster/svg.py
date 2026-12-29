# XFont | X F O N T | 2026-12-29
# @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
"""Compare identical Noto SVG pages at 8 MiB and unlimited instance budgets."""
import argparse
import re
import shutil
import subprocess
from pathlib import Path

WIDTH, HEIGHT = 788, 124
HTML = """<!doctype html><html lang="zh"><meta charset="utf-8">
<style>
@font-face{font-family:Color;src:url("glyphs.ttf")}
html,body{margin:0;background:white;color:#112233}body{font-family:Color;font-size:72px;line-height:96px;padding:14px}
</style><body>🍞🚙🥐🧅🥦🐈😀👩🏽‍💻</body></html>"""


def compare(driver, font, out):
    app = out / "app"
    app.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(font, app / "glyphs.ttf")
    (app / "index.html").write_text(HTML, encoding="utf-8")
    reference = None
    for budget in ("unlimited", "8"):
        frame = out / (budget + ".argb")
        result = subprocess.run([driver, "--app", app, "--backend", "roman", "--headless",
                                 "--frames", "1", "--budget-mib", budget, "--deny-network",
                                 "--viewport", f"{WIDTH}x{HEIGHT}", "--dump", frame], cwd=out,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                text=True, timeout=60, errors="replace")
        log = result.stdout
        (out / (budget + ".log")).write_text(log, encoding="utf-8")
        if result.returncode or "status=ok exceptions=0" not in log or "xf-missing" in log:
            raise RuntimeError(log[-600:])
        counters = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", log)}
        if counters["closed_blocks"] != 1 or counters["closed_live"] != counters["instance_bytes"]:
            raise RuntimeError("incomplete teardown")
        if budget == "8" and counters["heap_peak"] > 8*1024*1024:
            raise RuntimeError("instance over budget")
        data = frame.read_bytes()
        if len(data) != WIDTH*HEIGHT*4:
            raise RuntimeError("truncated frame")
        # Each cell must actually contain chromatic pixels, not an outline.
        for cell in range(8):
            count = 0
            for y in range(14, 110):
                start = 4*(y*WIDTH+14+cell*96)
                for p in range(start, start+4*96, 4):
                    b, g, r = data[p:p+3]
                    count += max(r,g,b)-min(r,g,b)>32
            if count < 128:
                raise RuntimeError(f"missing color in cell {cell}")
        if reference is not None and data != reference:
            raise RuntimeError("instance budget changed SVG output")
        reference = data
        print(font.name, budget, "heap_peak", counters["heap_peak"], "rss_peak", counters["rss_peak"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("driver", type=Path)
    parser.add_argument("fonts", type=Path, help="Google Fonts color-fonts/fonts directory")
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    for name in ("noto-picosvgz", "noto-untouchedsvgz"):
        compare(args.driver.resolve(), args.fonts/(name+".ttf"), args.out.resolve()/name)
