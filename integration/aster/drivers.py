#!/usr/bin/env python3
"""Build a pair of deterministic headless drivers from one Aster Unix Makefiles build."""
from pathlib import Path
import argparse
import shlex
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("src", type=Path)
parser.add_argument("build", type=Path)
parser.add_argument("--roman-object", type=Path, help="pin the same Roman object in both headless drivers")
parser.add_argument("--host", action="store_true", help="also relink the original-clock host for size comparisons")
args = parser.parse_args()
src, build = args.src.resolve(), args.build.resolve()
rt = build/"runtime"
demo = rt/"CMakeFiles/aster_view_demo.dir"
out = build/"xf-drivers"
out.mkdir(exist_ok=True)


def compile_unit(target, path):
    rules = rt/f"CMakeFiles/{target}.dir"
    # CMake places the cross compiler, target and sysroot before C_DEFINES.
    # flags.make alone only supplies the rest of the command.
    recipes = (rules/"build.make").read_text().splitlines()
    prefix = next((s.split("$(C_DEFINES)", 1)[0] for s in recipes
                   if "$(C_DEFINES)" in s and " -c " in s), None)
    if not prefix:
        raise SystemExit(f"Cannot determine the C compiler for {target} from {rules}/build.make")
    compiler = shlex.split(prefix.rsplit(" && ", 1)[-1])
    flags = (rules/"flags.make").read_text().splitlines()
    args = [s.split(" = ",1)[1] for s in flags if s.startswith(("C_DEFINES = ","C_INCLUDES = ","C_FLAGS = "))]
    dest = out/(path.name+".o")
    subprocess.run([*compiler, *shlex.split(" ".join(args)), "-I"+str(src/"host"), "-c",path,"-o",dest],
                   check=True,cwd=rt)
    return str(dest)


# Keep identical JS, HTML, CSS and input. Only the test platform clock changes.
code = (src/"host/view_demo.c").read_text()
for needle, replacement in [
    ("int main(int argc,char **argv)", """static uint64_t sample_time=1000000000;
static uint64_t sample_now(void *context) { (void)context; return sample_time; }
int main(int argc,char **argv)"""),
    ("config.platform=aster_posix_platform();", "config.platform=aster_posix_platform();config.platform.now_ns=sample_now;"),
    ("while (status==ASTER_OK && !host.quit && (!frames || shown<frames)) {",
     """while (status==ASTER_OK && !host.quit && (!frames || shown<frames)) {
        sample_time += 50000000;""")]:
    if code.count(needle)!=1:
        raise SystemExit(f"Unsupported view_demo.c anchor {needle}")
    code = code.replace(needle,replacement)
driver = out/"driver.c"
driver.write_text(code)
link = shlex.split((demo/"link.txt").read_text())
index = next(i for i,s in enumerate(link) if s.endswith("/view_demo.c.o"))
if args.roman_object:
    # A sibling Roman checkout may change between the reference and test builds.
    # Resolve its entry points before the static graphics archive in both hosts.
    link.insert(index+1,str(args.roman_object.resolve(strict=True)))
if args.host:
    cmd = link.copy()
    cmd[cmd.index("-o")+1] = str(out/"host")
    subprocess.run(cmd,cwd=rt,check=True)
link[index] = compile_unit("aster_view_demo",driver)
for name in ("control","xfont"):
    cmd = link.copy()
    cmd[cmd.index("-o")+1] = str(out/name)
    if name=="control":
        # Resolve the original text entry points before the static archive.
        cmd[index:index] = [compile_unit("aster_text",src/"src/text"/unit) for unit in ("layout.c","raster.c")]
    subprocess.run(cmd,cwd=rt,check=True)
