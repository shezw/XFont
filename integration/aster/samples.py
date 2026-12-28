#!/usr/bin/env python3
"""Headless differential test for XFont and Aster. Inputs are never modified."""
import argparse
import csv
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile

CJK = "NotoSansCJKsc-Regular.otf"
LATIN = "NotoSans-Regular.ttf"
# Coordinates are CSS pixels at 1x. Each interaction starts from a fresh process.
TABS = {
    "coffee-machine": [("craft", 500,32), ("profiles",607,32), ("beans",708,32), ("care",820,32)],
    "chinese-kiosk": [("menu", 500,32), ("combos",607,32), ("cart",708,32), ("member",820,32)],
    "music-player": [("library",120,260), ("saved",200,260)],
}


def click(path, x, y):
    records = bytearray()
    for kind, buttons in [(0, 1), (2, 0)]:
        event = bytearray(156)
        struct.pack_into("<4sIIIQQIIi", event, 0, b"AIN1", len(event), kind, 0, 0, 91, 0, buttons, 0)
        struct.pack_into("<fffff", event, 44, x, y, 0, 0, 0.5 if buttons else 0)
        records.extend(event)
    path.write_bytes(records)
    return ["--timed-replay", str(path)]


def prepare(app, name, fonts, stage):
    if name not in ("coffee-machine", "effects-showcase"):
        return app
    # Only add the declared missing symbols, never replace an existing face.
    shutil.copytree(app, stage)
    def subset(face, codes, license_name):
        dst = stage/face
        if dst.exists():
            raise RuntimeError(f"{dst} already exists, review the fallback set")
        subprocess.run(["hb-subset", fonts/face, "--unicodes="+codes,
                        "--output-file="+str(dst)], check=True)
        shutil.copyfile(fonts/license_name, stage/license_name)
        print(name, face, dst.stat().st_size, "bytes")
    if name == "effects-showcase":
        # Supplying any resource face turns off Aster's embedded Latin default.
        subset(LATIN, "0020-007E,00A0,00B1,00B7,00D7,00F7,2014,2022,2026", "noto-fonts-LICENSE.txt")
    subset(CJK, "2212" if name == "coffee-machine" else "2190,2192", "noto-cjk-LICENSE.txt")
    return stage


def frame(binary, app, output, dims, replay):
    budget = "8" if dims == (240, 280) else "unlimited"
    target = output.with_suffix(".argb")
    cmd = [binary, "--app", app, "--backend", "roman", "--headless", "--frames", "12" if replay else "1",
           "--budget-mib", budget, "--viewport", "%dx%d" % dims, "--dump", target, *replay]
    proc = subprocess.run(cmd, cwd=output.parent, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, errors="replace", timeout=40)
    log = proc.stdout
    output.with_suffix(".log").write_text(log)
    if proc.returncode or "status=ok exceptions=0" not in log or "video=meditation" not in log:
        raise RuntimeError(f"{output.name} failed ({proc.returncode}): {log[-350:]}")
    data = target.read_bytes()
    if len(data) != dims[0]*dims[1]*4:
        raise RuntimeError(f"Bad frame size at {output}")
    return data, log


def suite(args, stage):
    for name in [*TABS, "effects-showcase"]:
        variants = ["react", "vue"] if name in TABS else [""]
        if name == "music-player":
            variants.append("react-hd")
        for variant in variants:
            stem = name + ("-"+variant if variant else "")
            app = args.apps/name
            if variant:
                app = app/"dist"/variant
            dims = (1280,720)
            if name == "music-player":
                dims = (1920,1080) if variant == "react-hd" else (240,280)
            app = prepare(app, name, args.fonts, stage/stem)
            steps = [("home",0,0)]
            if variant in ("react","vue"):
                steps += TABS[name]
            for page, x, y in steps:
                key = stem+"-"+page
                replay = click(args.out/(key+".ainp"), x, y) if x else []
                base, _ = frame(args.control, app, args.out/(key+"-control"), dims, replay)
                actual, log = frame(args.xfont, app, args.out/(key+"-xfont"), dims, replay)
                runs = re.findall(r"xf-run (\d+) (\d+)", log)
                masks = re.findall(r"xf-glyph (\d+) (\d+) (\d+) (\d+) (\d+) (\d+)", log)
                missing = re.findall(r"xf-missing (U\+[0-9A-F]+)", log)
                if not runs or not masks or any(int(n) for _,n in runs) or any(int(g[1])==0 for g in masks):
                    raise RuntimeError(f"{key}: empty trace or missing glyph {missing}")
                if x and len(runs) <= home_runs:
                    raise RuntimeError(f"{key}: no new text after tap")
                if not x:
                    home_runs = len(runs)
                if base != actual:
                    diff = sum(a != b for a,b in zip(base,actual))
                    raise RuntimeError(f"{key}: {diff} different channel bytes")
                if shutil.which("ffmpeg"):
                    subprocess.run(["ffmpeg","-v","error","-y","-f","rawvideo","-pix_fmt","bgra",
                                    "-s","%dx%d" % dims,"-i",args.out/(key+"-xfont.argb"),
                                    "-frames:v","1",args.out/(key+".png")],check=True)
                print(f"{key}: {len(runs)} runs, {len(masks)} masks, identical",flush=True)
                yield [key,"%dx%d" % dims,len(runs),len(masks),0,0]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ["apps","control","xfont","fonts","out"]:
        parser.add_argument("--"+flag, type=lambda name:Path(name).resolve(), required=True)
    args = parser.parse_args()
    if args.control.samefile(args.xfont):
        parser.error("provide separate control and XFont binaries")
    args.out.mkdir(exist_ok=True,parents=True)
    with tempfile.TemporaryDirectory(dir=args.out) as temp:
        rows = list(suite(args,Path(temp)))
    with (args.out/"results.csv").open("w",newline="") as f:
        w = csv.writer(f,lineterminator="\n")
        w.writerow(["scene","viewport","shaped_runs","raster_calls","missing","different_bytes"])
        w.writerows(rows)


if __name__=="__main__":
    main()
