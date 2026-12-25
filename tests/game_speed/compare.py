#!/usr/bin/env python3
"""Compare how fast builds run the game's own code, offline (harness.c, build.sh).

  compare.py XBE CASES WORK OLD NEW [NEW ...] [--calls 60000] [--rounds 3] [--jobs 8] [--again]

OLD and NEW are programs made by build.sh (or build_windows.ps1). CASES holds lines "address calls", how often the
recorded race called each function. Every program first tries all functions on the same made-up memory; only the calls
that return in all of them and leave the same memory behind are timed, each build in turn, drawn by the recorded calls.
WORK keeps what was found, so a second run only times (--again looks for the cases once more).
"""
import argparse, os, re, statistics, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path


def find(program, xbe, cases, out, jobs, again, mode):
    if out.is_file() and not again and out.stat().st_mtime > os.path.getmtime(program):
        return out.read_text().splitlines()

    def share(n):
        # A share that dies goes on behind the function that ended it.
        r = subprocess.run([program, mode, xbe, cases, str(n), str(jobs * 4)], capture_output=True, text=True, errors="replace")
        return r.returncode, r.stdout.splitlines()

    with ThreadPoolExecutor(jobs) as pool:
        results = list(pool.map(share, range(jobs * 4)))
    bad = sum(1 for code, _ in results if code)
    lines = sorted(l for _, part in results for l in part if re.fullmatch(r"[0-9A-F]{8} \d \d+ [0-9a-f]{16} \d+ [0-9A-F]{8}", l))
    print(f"{Path(program).name}: {len(lines)} calls that return, {bad} of {len(results)} shares ended early", flush=True)
    out.write_text("\n".join(lines) + "\n")
    return lines


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("xbe"), p.add_argument("cases"), p.add_argument("work", type=Path), p.add_argument("programs", nargs="+")
    p.add_argument("--calls", type=int, default=60000), p.add_argument("--rounds", type=int, default=3)
    p.add_argument("--jobs", type=int, default=8), p.add_argument("--again", action="store_true")
    p.add_argument("--direct", action="store_true", help="only direct calls, no made-up virtual ones: here every difference counts")
    p.add_argument("--core", type=int, default=2)
    a = p.parse_args()
    a.work.mkdir(parents=True, exist_ok=True)
    found = [find(os.path.abspath(x), a.xbe, a.cases, a.work / f"{Path(x).name}.found", a.jobs, a.again, "find-direct" if a.direct else "find") for x in a.programs]
    tables = [{tuple(x.split()[:2]): x.split() for x in f} for f in found]
    same = [k for k in tables[0] if all(k in t and t[k][3] == tables[0][k][3] and t[k][5] == tables[0][k][5] for t in tables)]
    differ = [k for k in tables[0] if all(k in t for t in tables) and k not in set(same)]
    lines = [" ".join((k[0], k[1], tables[0][k][2])) for k in same]
    use = a.work / "same.txt"
    use.write_text("\n".join(lines) + "\n")
    calls = sum(float(v) for v in {l.split()[0]: l.split()[2] for l in lines}.values())
    everything = sum(float(l.split()[1]) for l in open(a.cases) if len(l.split()) == 2)
    print(f"{len(same)} calls of {len({k[0] for k in same})} functions leave the same memory in all builds"
          f" ({100 * calls / everything:.0f} % of the recorded calls); {len(differ)} differ")
    (a.work / "differ.txt").write_text("\n".join(" ".join(k) + "  " + "  ".join(" ".join(t[k][3:]) for t in tables) for k in differ) + "\n")
    times = {x: [] for x in a.programs}
    pin = ["taskset", "-c", str(a.core)] if os.name != "nt" else []
    for _ in range(a.rounds):
        for x in a.programs:
            r = subprocess.run([*pin, os.path.abspath(x), "time", a.xbe, str(use), str(a.calls)], capture_output=True, text=True, errors="replace")
            got = [float(m) for m in re.findall(r"([\d.]+) ns a call", r.stdout)]
            if not got:
                print(f"{x}: no time ({r.returncode}) {r.stdout[-300:]} {r.stderr[-300:]}")
            times[x] += got[1:]
            last = r.stdout.strip().splitlines()[-1:] or [""]
        print(" ", last[0], flush=True)
    base = statistics.median(times[a.programs[0]] or [float("nan")])
    for x in a.programs:
        t = times[x] or [float("nan")]
        print(f"{x}: {statistics.median(t):8.1f} ns a call (fastest {min(t):.1f}, slowest {max(t):.1f})  {statistics.median(t) / base:.3f} of the first")


if __name__ == "__main__":
    sys.exit(main())
