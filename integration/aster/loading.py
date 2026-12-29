#!/usr/bin/env python3
# XFont | X F O N T | 2026-12-29
# @link https://github.com/shezw/XFont | @author shezw | @email hello@shezw.com
"""Run Aster's real loading pages and compare select labels on the host's own theme."""
import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import threading


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def loading(aster, runtime, app, work):
    for token, flags in (("ttf", []), ("ttf-layout", ["--layout-first"]),
                         ("woff2-ttf", ["--woff2", "ttf"]),
                         ("woff2-otf", ["--woff2", "otf"]),
                         ("registration", ["--registration"])):
        target = work/token
        subprocess.run([sys.executable, aster/"tests/modern_web/font_ready.py",
                        "cairo", runtime/"aster_view_demo", app, target, *flags],
                       check=True, stdout=subprocess.DEVNULL, timeout=60)
        r = json.loads((target/"result.json").read_text())
        require(r["passed"], r)
        w, p = r["widths"], r["pixels"]
        require(w["waiting"] == w["fallback"] and w["after"] == w["reference"]
                and w["after"] != w["waiting"] and not p["reference_difference"], r)
        print(f'{token}: {len(r["checks"])} checks, {w["waiting"]} -> {w["after"]} px, '
              f'{p["ink"]} ink, {p["fallback_difference"]} different from fallback')


def controls(aster, runtime, app, work):
    from PIL import Image, ImageChops
    assets = aster/"tests/assets/icon-fonts"
    body = (assets/"AsterIcons-ttf.woff2").read_bytes()
    original = (assets/"AsterIcons.ttf").read_bytes()
    width, height = 180, 96
    # The empty control uses the same styling as the label, including the arrow.
    # Hold the response until the pre-deadline frame is on disk. A missing
    # request, an empty control or a visible fallback cannot pass all three cases.
    def render(mode):
        stop = threading.Event()
        requests = []
        page = b"""<!doctype html><meta charset=utf-8><style>
@font-face{font-family:Gate;src:url('/gate.woff2') format('woff2');font-display:block}
body{margin:0}select{position:absolute;left:8px;width:152px;height:36px;font:20px Gate}
</style><select style="top:4px"><option>home</option></select>
<select style="top:52px"><option></option></select>"""
        if mode == "original":
            page = page.replace(b"/gate.woff2') format('woff2')", b"/gate.ttf')")
        elif mode == "fallback":
            page = page.replace(b"20px Gate", b"20px sans-serif")

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, *_):
                pass

            def do_GET(self):
                requests.append(self.path)
                if self.path == "/":
                    data, mime = page, "text/html;charset=utf-8"
                elif self.path == "/gate.woff2":
                    if mode == "waiting":
                        stop.wait(15)
                        return
                    data, mime = body, "font/woff2"
                elif self.path == "/gate.ttf":
                    data, mime = original, "font/ttf"
                else:
                    self.send_error(404)
                    return
                self.send_response(200)
                self.send_header("Content-Length", str(len(data)))
                self.send_header("Content-Type", mime)
                self.end_headers()
                self.wfile.write(data)

        output = work/f"select-{mode}.argb"
        with ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
            worker = threading.Thread(target=server.serve_forever, args=(.02,), daemon=True)
            worker.start()
            try:
                proc = subprocess.run([runtime/"aster_view_demo", "--app", app, "--entry",
                        f"http://127.0.0.1:{server.server_port}/", "--run-ms", "800",
                        "--backend", "cairo", "--budget-mib", "unlimited",
                        "--viewport", f"{width}x{height}", "--dump", output],
                        capture_output=True, text=True, timeout=15)
                (work/f"select-{mode}.log").write_text(proc.stdout + proc.stderr)
                require(proc.returncode == 0, proc.stderr[-500:])
            finally:
                stop.set()
                server.shutdown()
                worker.join()
        expected = [] if mode == "fallback" else ["/gate.ttf" if mode == "original" else "/gate.woff2"]
        require([url for url in requests if url != "/"] == expected, (mode, requests))
        data = output.read_bytes()
        size = int((len(data)/(4*width*height)) ** .5)
        require(size > 0 and 4*width*height*size**2 == len(data), "unexpected viewport")
        frame = Image.frombytes("RGBA", (width*size, height*size), data, "raw", "BGRA").convert("RGB")
        frame.save(work/f"select-{mode}.png")
        def crop(top):
            return frame.crop((8*size, top*size, 160*size, (top+36)*size))
        actual, empty = crop(4), crop(52)
        require(len(empty.getcolors(65536) or ()) > 1, "select was not painted")
        return actual, empty

    def diff(a, b):
        return sum(rgb != (0, 0, 0) for rgb in ImageChops.difference(a, b).getdata())

    waiting, blank = render("waiting")
    loaded, empty = render("loaded")
    reference, _ = render("original")
    fallback, _ = render("fallback")
    delta = [diff(waiting, blank), diff(loaded, reference), diff(loaded, empty), diff(loaded, fallback)]
    require(delta[:2] == [0, 0] and min(delta[2:]) > 40, delta)
    print(f"select: waiting equals empty, WOFF2 equals TTF, {delta[2]} ink, {delta[3]} different from fallback")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("aster", type=Path)
    ap.add_argument("build", type=Path)
    ap.add_argument("--output", type=Path)
    ap.add_argument("--controls-only", action="store_true")
    args = ap.parse_args()
    with tempfile.TemporaryDirectory(prefix="xf-loading-") as tmp:
        work = (args.output or Path(tmp)).resolve()
        work.mkdir(parents=True, exist_ok=True)
        runtime = args.build.resolve()/"runtime"
        app = runtime/"text-fixtures/app"
        if not args.controls_only:
            loading(args.aster.resolve(), runtime, app, work)
        controls(args.aster.resolve(), runtime, app, work)
