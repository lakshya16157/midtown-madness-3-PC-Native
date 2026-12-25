#!/usr/bin/env python3
"""build_windows.py BUILD-DIR OUT.exe [--game-code DIR] [--config RelWithDebInfo]

The measuring program (harness.c) with the objects of a finished Windows build, in place of its main.c. --game-code: a
folder with other objects for the recompiled files (recomp_0000.obj, ...). Run it after scripts/enter-env.ps1.
"""
import argparse, re, subprocess, sys
from pathlib import Path

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("build", type=Path), p.add_argument("out", type=Path)
p.add_argument("--game-code", type=Path), p.add_argument("--config", default="RelWithDebInfo")
a = p.parse_args()
build, out = a.build.resolve(), a.out.resolve()
here = Path(__file__).resolve().parent
ninja = ["ninja", "-C", str(build), "-f", f"build-{a.config}.ninja"]
commands = subprocess.run([*ninja, "-t", "commands", "mm3_recomp"], capture_output=True, text=True).stdout.splitlines()
main = next(c for c in commands if re.search(r"-c \S*[\\/]src[\\/]main\.c$", c))
obj = out.with_suffix(".obj")
main = re.sub(r"/Fo\S+", lambda m: f"/Fo{obj}", main)
main = re.sub(r"/Fd\S+ /FS |/Fd\S+ ", "", main).replace(" /Zi ", " /Z7 ")
main = re.sub(r"/showIncludes ?", "", main)
main = re.sub(r"-c \S+$", lambda m: f"-DRECOMP_GENERATED_CODE_USER -w -c {here / 'harness.c'}", main)
main = main.replace(" /c ", " ")
subprocess.run(main, cwd=build, check=True)
# The link's list of objects: ninja writes it for the link only, so it is read from the build file.
text = (build / "CMakeFiles" / f"impl-{a.config}.ninja").read_text(encoding="utf-8")
block = re.search(r"^build RelWithDebInfo\\mm3_recomp\.exe[^\n]*?: \S+ (.*?)\n((?:  .*\n)+)".replace("RelWithDebInfo", a.config), text, re.M)
inputs = block.group(1).split(" | ")[0].split(" || ")[0].replace("$:", ":")
libs = re.search(r"^  LINK_LIBRARIES = (.*)$", block.group(2), re.M).group(1).replace("$:", ":")
objects = inputs.split()
main_obj = next(o for o in objects if o.replace("/", "\\").endswith(r"src\main.c.obj"))
objects[objects.index(main_obj)] = str(obj)
if a.game_code:
    swapped = 0
    for i, o in enumerate(objects):
        m = re.search(r"(?:hooked_chunks|fast_chunks)[\\/](\w+)\.c\.obj$", o)
        if m and (a.game_code / f"{m.group(1)}.obj").is_file():
            objects[i] = str((a.game_code / f"{m.group(1)}.obj").resolve())
            swapped += 1
    print(f"{swapped} files of game code from {a.game_code}")
rsp = out.with_suffix(".rsp")
rsp.write_text("\n".join(objects) + "\n" + libs + "\n", encoding="utf-8")
link = next(m.group(0) for c in commands[-3:] for m in [re.search(r'(?:"[^"]+link\.exe"|\S+link\.exe)', c)] if m)
r = subprocess.run([link.strip('"'), "/nologo", f"@{rsp}", f"/out:{out}", f"/pdb:{out.with_suffix('.pdb')}", "/machine:x64", "/debug",
                    "/INCREMENTAL:NO", "/subsystem:console", "/ENTRY:mainCRTStartup"], cwd=build, capture_output=True, text=True, errors="replace")
print("\n".join(l for l in r.stdout.splitlines() if "error" in l or "unresolved" in l)[:4000])
sys.exit(r.returncode)
