"""How long the most called generated functions take in the released form (register cache, x87 and
integer registers in locals) and in the register-passing form (scripts/mm3_gen_fast.py), on this processor.

    python3 tests/mm3_gen_speed.py --keep DIR [--top 1500] [--cc clang] [--jobs 12] [--reuse]

Every function runs from the same random registers and memory in both forms, its callees replaced by stubs
(tests/mm3_gen_fast_regression.py has the harness and checks the results). The total weighs each function by its
calls in recorded play sessions (android/play-counts.json.gz). Callees count for neither form, so what
passing registers saves inside them is not in these numbers.
"""
import argparse
import gzip
import json
import math
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "scripts"), str(ROOT / "tests")]
import mm3_gen_fast as fast  # noqa: E402
import mm3_gen_fast_regression as regression  # noqa: E402
import mm3_gen_register_cache as cache  # noqa: E402
import mm3_gen_x87_locals as x87  # noqa: E402
import mm3_gen_x87_static as depth  # noqa: E402

MAIN = r"""
#include <x86intrin.h>
static void nothing(void) { }
static inline uint64_t ticks(void) { unsigned a; _mm_lfence(); { uint64_t t = __rdtscp(&a); _mm_lfence(); return t; } }
static double timed(fn_t fn, uint32_t seed, int rounds)
{
    uint64_t best = ~0ull;
    int k;
    for (k = 0; k < rounds; k++) {
        int i;
        uint64_t t0, t;
        s_seed = seed;
        if (k < 3 || touched_count < 6) for (i = 0; i < touched_count; ++i) fill(touched[i]);
        setup(seed);
        if (sigsetjmp(s_out, 0)) return 0;
        t0 = ticks(); fn(); t = ticks() - t0;
        if (t < best) best = t;
    }
    return (double)best;
}
int main(int argc, char **argv)
{
    unsigned f, c, bad = 0;
    int rounds = argc > 1 ? atoi(argv[1]) : 60, share = argc > 2 ? atoi(argv[2]) : 0, shares = argc > 3 ? atoi(argv[3]) : 1;
    static char altstack[1 << 16];
    stack_t ss = { .ss_sp = altstack, .ss_size = sizeof altstack };
    struct sigaction sa;
    double none = 1e9, hz;
    base = mmap(NULL, 0x100010000ull, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (base == MAP_FAILED) { puts("FAIL no 4 GiB reservation"); return 2; }
    g_xbox_mem_offset = (ptrdiff_t)base;
    sigaltstack(&ss, NULL);
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_fault; sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    sigaction(SIGSEGV, &sa, NULL); sigaction(SIGBUS, &sa, NULL); sigaction(SIGFPE, &sa, NULL);
    sigaction(SIGILL, &sa, NULL); sigaction(SIGTRAP, &sa, NULL); sigaction(SIGALRM, &sa, NULL);
    { double t0 = now(); uint64_t a = ticks(); while (now() - t0 < 5e7) { } hz = (double)(ticks() - a) / (now() - t0); }
    for (c = 0; c < 50; c++) { double t = timed(nothing, 1, 20); if (t < none) none = t; }
    for (f = share; f < pair_count; f += shares) {
        double a = 0, b = 0; unsigned n = 0;
        s_shape[0] = pairs[f].args; s_shape[1] = pairs[f].left; s_shape[2] = pairs[f].deepest; s_tail = pairs[f].takes >> 1 & 1;
        s_handed = pairs[f].takes >> 2; s_gives[0] = pairs[f].writes; s_gives[1] = pairs[f].wanted;
        for (c = 0; c < 12 && n < 4; c++) {
            Result ra, rb;
            uint32_t seed;
            double ta, tb;
            s_profile = c % 3;
            seed = mix(f * 7919u + c + 1 + s_profile * 0x10001u);
            run_one(pairs[f].original, seed, &ra, 12);
            if (ra.stop || (pairs[f].takes && ra.logs) || ra.touched > 200) continue;
            run_one(pairs[f].fast, seed, &rb, 240);
            if (s_above || rb.stop || ra.calls != rb.calls || (!has_nan(&ra) && ra.memory != rb.memory)) { bad++; continue; }
            limit(0);
            ta = timed(pairs[f].original, seed, rounds); tb = timed(pairs[f].fast, seed, rounds);
            if (ta <= 0 || tb <= 0) continue;
            ta -= none; tb -= none;
            a += (ta < 1 ? 1 : ta) / hz; b += (tb < 1 ? 1 : tb) / hz; n++;
        }
        if (n) printf("TIME %s %.2f %.2f %u\n", pairs[f].name, a / n, b / n, n);
    }
    printf("DONE differing %u\n", bad);
    return 0;
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--keep", required=True)
    parser.add_argument("--top", type=int, default=1500)
    parser.add_argument("--cc", default="clang")
    parser.add_argument("--flags", default="", help="more flags for both forms")
    parser.add_argument("--jobs", type=int, default=12)
    parser.add_argument("--reuse", action="store_true")
    parser.add_argument("--rounds", default="40")
    parser.add_argument("--cores", default="0,2,4,6,8,10")
    parser.add_argument("--plan", help="where the analysis is kept", default=None)
    args = parser.parse_args()
    folder = Path(args.keep)
    folder.mkdir(parents=True, exist_ok=True)
    guest = json.loads(gzip.open(ROOT / "android/play-counts.json.gz").read())["guest"]
    order = [n for n, c in sorted(((n, v[0]) for n, v in guest.items()), key=lambda p: -p[1]) if c]
    hot = set(order[:args.top])
    program = folder / "speed"
    if not args.reuse:
        released, chunks = {}, []
        texts = [(p.stem, fast.load(p)) for p in sorted((ROOT / "src/recomp/gen").glob("recomp_0*.c"))]
        for _, text in texts:                                   # as released, before the settings change
            for m in fast.FUNCTION.finditer(text):
                if m.group(1) in hot and m.group(1) not in released:
                    released[m.group(1)] = cache.transform(m.group(0), True, True)[0]
        x87.configure_fast()
        for stem, text in texts:
            chunks.append((stem, cache.transform(text, x87_locals=True)[0]))
        names = re.compile(r"recomp_0\d+\.c|recomp_dispatch\.c")
        hand = [fast.load(p) for p in [*(ROOT / "src").glob("*.c"), *(ROOT / "src/mods").glob("*.c"), *(ROOT / "src/recomp/gen").glob("*.c")]
                if not (p.parent.name == "gen" and names.fullmatch(p.name))]
        plan = fast.analyse([p for _, p in chunks], (), hand, cache=Path(args.plan) if args.plan else folder / "plan.pickle")
        every, infos = plan.fast, plan.x87
        x87.PURE = x87.FAST_PURE
        voids, seen, chosen, callees, real = set(), set(), [], set(), {}
        old, new = [], []
        for _, passed in chunks:
            for m in fast.FUNCTION.finditer(passed):
                name = m.group(1)
                if name in ("sub_000957D0", "sub_00097AA4"):
                    real[name] = cache.transform(f"{m.group(0)}".replace("    RECOMP_GEN_PROLOGUE\n", ""))[0]
                if name in seen or name not in every or name not in hot:
                    continue
                seen.add(name)
                if plan.frames[name].odd or plan.frames[name].tried and plan.frames[name].lost:
                    continue
                original = released[name]
                if [c for c in set(fast.CALL.findall(original)) if c.startswith(("mm3_", "xbox_", "recomp_debug", "RECOMP_UNIMPL"))]:
                    continue
                chosen.append(name)
                callees.update(regression.CALLEE.findall(original[original.index("{"):]))
                old.append(regression.in_range(original).replace(f"void {name}(void)", f"void orig_{name}(void)", 1))
                body = passed[m.start():m.end()]
                local = "RECOMP_X87_ENTER" in body
                text, _ = fast.transform((x87.REDEFINE if local else "") + body + (x87.RESTORE if local else ""), plan, voids)
                f = fast.fast_name(name)
                text = text.replace(f"RecompRegs {f}(RECOMP_FAST_PARAMS)", f"RecompRegs t{f}(RECOMP_FAST_PARAMS)", 1)
                text = re.sub(rf"RECOMP_FAST_WRAPPER(\w*)\({name}, {f}\b", rf"RECOMP_FAST_WRAPPER\1(t{name}, t{f}", text, count=1)
                new.append(regression.in_range(text))
                # Calls through a constant pointer are direct in the new form.
                callees.update("sub_" + n for n in re.findall(r"\b(?:sub|fs)_([0-9A-F]{8}(?:_original)?)\b", text[text.index("{"):]) if "sub_" + n != name)
        for t in hand:
            for m in re.finditer(r"(?ms)^void (sub_00094FC0|sub_00094FFB)\(void\)\n?[^\n;]*\{.*?^\}", t):
                real.setdefault(m.group(1), m.group(0))
        callees = sorted(callees)
        shutil.copyfile(ROOT / "src/mm3_recomp_types.h", folder / "recomp_types.h")
        (folder / "recomp_fast_funcs.h").write_text("")
        (folder / "callees.h").write_text("".join(
            f"void {n}(void); RECOMP_FAST_ABI RecompRegs {fast.fast_name(n)}(RECOMP_FAST_PARAMS);\n" for n in callees))
        (folder / "callees_a.h").write_text("".join(f"void {n}(void);\n" for n in callees))

        def stub(i, n):
            f = fast.fast_name(n)
            if n in real:
                return f"void {n}(void);\nREAL_STUB({f}, {n})\n"
            known, frame, live = depth.effect(infos, n), plan.frames.get(n) or plan.frames.get(n + "_original"), plan.live.get(n)
            shape = f"0x{i * 2654435761 & 0xFFFFFFFF:08X}u, " + (f"{known[1]}, {known[0]}" if known else "0, BY_SITE")
            pops = frame.pops if frame and frame.pops is not None else -1
            if frame and frame.never or n == "sub_00097AC3":
                pops = 0
            if n in plan.hand:
                pops = plan.hand[n] if plan.hand[n] is not None else -1
            shape += f", {pops}, " + (f"{live.needs}, {live.writes}, {live.wanted}, {sum(fast.BITS[r] for r in frame.lost)}" if n in every else "255, 7, 7, 0")
            return f"static const Stub s_{i} = {{ {shape} }}; void {n}(void) {{ stub_effect(&s_{i}); }}\nFAST_STUB({f}, s_{i})\n"
        stubs = "".join(stub(i, n) for i, n in enumerate(callees, 1))
        leaves = set()
        for name in chosen:
            for (n, k), one in infos[name].guesses.items():
                pushed = re.findall(r"(?:PUSH32|RECOMP_DROP_RET)\((?:g_)?esp, 0x([0-9A-F]{8})u\)", plan.bodies[name].split("\n")[n])
                if one and pushed:
                    leaves.add(int(pushed[-1], 16))
        stubs += (f"const uint32_t one_result[] = {{ {', '.join(f'0x{v:08X}u' for v in sorted(leaves)) or '0'} }};\n"
                  f"const unsigned one_result_count = {len(leaves)};\n")
        where = {at: pops - (0 if pops >= 0 else pops) for name in chosen for at, pops in plan.frames[name].sites.items() if at}
        stubs += (f"const Site sites[] = {{ {', '.join(f'{{0x{v:08X}u, {where[v]}}}' for v in sorted(where)) or '{0, 0}'} }};\n"
                  f"const unsigned site_count = {len(where)};\n")
        pairs = "".join(f"void orig_{n}(void); void t{n}(void);\n" for n in chosen)
        pairs += "const struct Pair pairs[] = {\n" + "".join(
            f'    {{"{n}", orig_{n}, t{n}, {infos[n].args}, {infos[n].args + infos[n].net}, {infos[n].deepest}, '
            f'{regression.takes(infos[n])}, {plan.live[n].writes}, {plan.live[n].wanted}}},\n' for n in chosen) + "};\n"
        pairs += f"const unsigned pair_count = {len(chosen)};\n"
        head, _ = regression.HARNESS.split("static unsigned char *saved;", 1)
        head += ("extern const struct Pair { const char *name; fn_t original, fast; int args, left, deepest, takes, writes, wanted; } pairs[];\n"
                 "extern const unsigned pair_count;\n"
                 "static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e9 + t.tv_nsec; }\n")
        (folder / "harness.c").write_text(head + stubs + pairs + MAIN)
        work = [folder / "harness.c"]
        for kind, parts, extra in (("a", old, "callees_a.h"), ("b", new, "callees.h")):
            size = max(1, len(parts) // 16 + 1)
            for k in range(0, len(parts), size):
                source = folder / f"{kind}_{k // size:02}.c"
                source.write_text(f'#include "recomp_types.h"\n#include "{extra}"\n' + "".join(parts[k:k + size]), errors="surrogateescape")
                work.append(source)
        (folder / "real_a.c").write_text('#include "recomp_types.h"\n' + "".join(t + "\n" for t in real.values() if "RECOMP_GEN_PROLOGUE" in t))
        (folder / "real_b.c").write_text("#undef RECOMP_GENERATED_CODE\n#undef MM3_GEN_REGISTER_CACHE\n"
                                         '#include "recomp_types.h"\nvoid sub_00097AA4(void);\n' +
                                         "".join(t + "\n" for t in real.values() if "RECOMP_GEN_PROLOGUE" not in t))
        work += [folder / "real_a.c", folder / "real_b.c"]
        flags = ["-O2", "-w", "-std=gnu11", "-fwrapv", "-fno-strict-aliasing", "-mtune=znver2", "-fno-pic", "-DRECOMP_GUEST_SLOT=1", "-DRECOMP_GUEST_SLOT_POINTER=1",
                 "-DMM3_GEN_REGISTER_CACHE=1", "-DRECOMP_GENERATED_CODE", f"-I{folder}", f"-I{ROOT}/src", f"-I{ROOT}/src/recomp/gen",
                 f"-I{ROOT}/src/compat/posix", f"-I{ROOT}/tools/xboxrecomp/src/kernel", *args.flags.split()]
        passing = ["-DMM3_GEN_FAST=1", "-mllvm", "-fixup-byte-word-insts=0"]
        undefined = ["-Xclang", "-no-enable-noundef-analysis"]          # clang 14 has nothing to switch off
        if not subprocess.run([args.cc, *undefined, "-xc", "-c", "-", "-o", "/dev/null"], input=b"", capture_output=True).returncode:
            passing += undefined

        def build(source):
            out = source.with_suffix(".o")
            done = subprocess.run([args.cc, *flags, *(passing if source.name[0] in "bh" or source.name.startswith("real") else []),
                                   "-c", str(source), "-o", str(out)], capture_output=True, text=True)
            return out, done
        objects = []
        with ThreadPoolExecutor(max_workers=args.jobs) as pool:
            for out, done in pool.map(build, work):
                if done.returncode:
                    print("\n".join([line for line in done.stderr.splitlines() if "error" in line][:12]))
                    raise SystemExit(f"{out.name} did not compile")
                objects.append(str(out))
        subprocess.run([args.cc, "-no-pie", *objects, "-lm", "-o", str(program)], check=True)
        print(f"{len(chosen)} functions in both forms", flush=True)
    cores = [int(c) for c in args.cores.split(",")]              # one of each pair that shares a core

    def share(k):
        return subprocess.run(["taskset", "-c", str(cores[k]), str(program), args.rounds, str(k), str(len(cores))], capture_output=True, text=True)
    lines, differing = [], 0
    with ThreadPoolExecutor(max_workers=len(cores)) as pool:
        for done in pool.map(share, range(len(cores))):
            part = done.stdout.splitlines()
            if done.returncode or not part or not part[-1].startswith("DONE"):
                print(f"a part ended early (exit {done.returncode}) {done.stderr[-200:]}")
            else:
                differing += int(part[-1].split()[-1])
            lines += part
    print(f"{differing} cases left out: the two forms went different ways (calls made direct, stand-ins for callees)")
    rows = []
    for line in lines:
        if line.startswith("TIME"):
            _, name, a, b, n = line.split()
            rows.append((name, float(a), float(b), guest[name][0]))
    old_total, new_total = sum(r[1] * r[3] for r in rows), sum(r[2] * r[3] for r in rows)
    covered = sum(r[3] for r in rows) / sum(v[0] for v in guest.values())
    print(f"{len(rows)} functions timed, {covered:.0%} of all recorded calls")
    print(f"weighted by calls: {new_total / old_total:.3f} of the released form's time; "
          f"geometric mean of the functions {math.exp(sum(math.log(r[2] / r[1]) for r in rows) / len(rows)):.3f}")
    rows.sort(key=lambda r: -r[1] * r[3])
    for name, a, b, n in rows[:14]:
        print(f"  {name:24} {a:8.1f} -> {b:8.1f} ns  {a * n / old_total:6.1%} of the time")
    (folder / "times.json").write_text(json.dumps(rows))


if __name__ == "__main__":
    main()
