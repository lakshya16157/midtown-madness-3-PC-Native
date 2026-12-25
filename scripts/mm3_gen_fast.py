"""Generated functions that pass the guest's registers in host registers
(CMakeLists.txt, MM3_GEN_FAST; clang only).

Generated code keeps eax..edi, esp and ebp in the thread's register file, so
every guest instruction loads and stores there, and a value handed from one
function to the next always goes through memory. mm3_gen_gpr_locals.py puts the
registers in locals, but only in functions that call nothing: writing them back
and reading them again around each call cost more than it saved. Here the calls
carry them:

    RecompRegs fs_X(eax, ecx, edx, ebx, esp, ebp, esi, edi, base)   the body
    void sub_X(void)      loads them from the register file, runs fs_X, stores
                          them back: the entry for host code, the dispatch table
                          and the few functions left as they were

A direct call between two such functions names fs_X. An indirect call keeps the
fs_X it found beside the guest address it was for (recomp_fast_of). Any other
call (a host hook, a kernel export) gets the register file written before it
and read after it, so it sees exactly what it saw before.

A call carries only what the callee uses and gives back only what a caller uses
(mm3_gen_live.py). A function proven to give ebx, esi, edi, ebp and the stack back
as the convention says (mm3_gen_frames.py; 96% of the calls played) does not return
them: its caller has them. Then the pushes and pops that save them do nothing but
move the stack pointer, and neither does the push of a return address nobody reads.
RECOMP_FAST_CHECK builds them all in full and checks each proof as it runs.

In game code the guest memory accesses are ordinary ones instead of volatile:
the compiler may combine them and drop repeated ones between calls. A loop
label is a compiler barrier, so a loop that waits for another thread still
reads memory every time round. The sections that drive the hardware (LIBRARY
below) keep volatile accesses.

    python mm3_gen_fast.py <output folder> <hooked chunk>...

writes each chunk's new text to the output folder (only when it changed), and
beside them recomp_fast_funcs.h and recomp_fast_table.c.
"""
import hashlib
import pickle
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import mm3_gen_frames as frame_proofs  # noqa: E402
import mm3_gen_live as liveness  # noqa: E402
import mm3_gen_x87_locals as x87  # noqa: E402
import mm3_gen_x87_static as depth  # noqa: E402

FUNCTION = re.compile(r"(?ms)^void (\w+)\(void\)\n\{\n(.*?)^\}\n")
NAME = re.compile(r"sub_([0-9A-F]{8})(_original)?")
CALL = re.compile(r"\b([A-Za-z_]\w*)\(")
FORBIDDEN = ("setjmp(", "longjmp(", "RECOMP_GPR_ENTER", "goto *")
PROLOGUE = "    RECOMP_GEN_PROLOGUE\n"
# XBE sections whose code talks to the hardware or to other threads without locks:
# DSOUND, XONLINE + XNET, D3D, XACTENG + XPP.
LIBRARY = ((0x2764A0, 0x29620C), (0x296220, 0x2C11D0), (0x33F960, 0x353148), (0x353160, 0x361EF0),
           (0x957D0, 0x957D1))         # and _chkstk, whose reads are its purpose
ABI_CALL = re.compile(r"\bRECOMP_ABI_CALL\(\s*(?:0x[0-9A-Fa-f]+u?|\w+)\s*,\s*(sub_[0-9A-F]{8}(?:_original)?)\s*\)")
DIRECT = re.compile(r"(?<![\w(])(sub_[0-9A-F]{8}(?:_original)?)\(\);")
RETURN = re.compile(r"\breturn;")
LABEL = re.compile(r"(?m)^(loc_[0-9A-F]{8}\w*): ;")
GOTO = re.compile(r"\bgoto (loc_[0-9A-F]{8}\w*);")
ESP_WRITE = re.compile(r"(?<![\w.])(g_esp|esp) = ([^;=][^;]*);")
ESP_PLAIN = re.compile(r"(?:g_esp|esp) [-+] (?:0x[0-9A-Fa-f]+|\d+)u?")
# One register and a small constant: the sum cannot wrap for an address that is valid at all.
NEAR = re.compile(r"\b(S?MEM(?:8|16|32|64|F|D))\((e[a-ds][xipb]|edi|ebp|esp)(?: \+ (-?(?:0x[0-9A-Fa-f]+|\d+)))?\)")
VOID = re.compile(r"\bvoid\s+((?:mm3_|xbox_|recomp_)\w+)\s*\(")
DECLARED = re.compile(r"\b(?:extern\s+)?(?:void|int|float|double|uint32_t|uint16_t|uint8_t)\s+$")


def near(m):
    value = int(m.group(3) or "0", 0)
    if not -0x8000 < value < 0x8000:
        return m.group(0)
    return f"{m.group(1)}_AT({m.group(2)}, {value})"


def close(text, at):
    """The index after the parenthesis that closes the one at `at`."""
    depth = 0
    for i in range(at, len(text)):
        depth += (text[i] == "(") - (text[i] == ")")
        if not depth:
            return i + 1
    raise ValueError("unbalanced")


def host_calls(body, voids):
    """Every call of a function that is not known to be pure, with the registers written
    back before it and read after it."""
    out, last = [], 0
    for m in CALL.finditer(body):
        name = m.group(1)
        if m.start() < last or x87.PURE.fullmatch(name) or DECLARED.search(body[max(0, m.start() - 24):m.start()]):
            continue
        if name in ("defined", "__attribute__", "__asm__") or name.startswith("__builtin"):
            continue
        end = close(body, m.end() - 1)
        kind = "RECOMP_HOST_VOID" if name in voids else "RECOMP_HOST_VALUE"
        out.append(body[last:m.start()] + f"{kind}({body[m.start():end]})")
        last = end
    return "".join(out) + body[last:]


def eligible(name, body):
    return bool(NAME.fullmatch(name)) and body.startswith(PROLOGUE) and not any(t in body for t in FORBIDDEN)


def library(name):
    va = int(NAME.fullmatch(name).group(1), 16)
    return any(lo <= va < hi for lo, hi in LIBRARY)


RETURN_DROPPED = re.compile(r"\bRECOMP_DROP_RET(\([^()]*\);[^\n]*?\b(sub_[0-9A-F]{8}(?:_original)?)\b)")


def fast_name(name):
    return "fs_" + name[4:]


def plain(body):
    """The body without the write-backs the x87 pass put around calls and returns."""
    body = re.sub(r"\{ RECOMP_X87_FLUSH\(\); (sub_\w+\(\);) RECOMP_X87_RELOAD\(\); \}", r"\1", body)
    return body.replace("{ RECOMP_X87_FLUSH(); return; }", "return;")


REGISTERS = ("eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi")
BITS = {"eax": 1, "ecx": 2, "edx": 4, "ebx": 8, "esi": 16, "edi": 32, "ebp": 64}
CONSTANT_CALL = re.compile(r"\bRECOMP_ICALL_SAFE(?:_CC)?\(0x([0-9A-F]{8})u, _icall_esp\);")
MANUAL = re.compile(r"xbox_va == 0x([0-9A-F]{8})u\)\s*return (\w+);")
HAND = re.compile(r"(?ms)^void (sub_[0-9A-F]{8})\(void\)\n?[^\n;]*\{(.*?)^\}")


CALL_AT = r"PUSH32\((g_esp|esp), 0x([0-9A-F]{8})u\); RECOMP_ABI_CALL\(0x%s, sub_%s\);"
FTOL = re.compile(CALL_AT % ("001F0399u", "001F0399"))
MATRIX = re.compile(CALL_AT % ("00259982u", "00259982"))
VERTEX = re.compile(CALL_AT % ("00069807u", "00069807"))
DIRECT_CALL = re.compile(r"PUSH32\((g_esp|esp), 0x([0-9A-F]{8})u\); RECOMP_ABI_CALL\(0x([0-9A-F]{8})u, sub_\3\);")
# Functions replaced by hand that only watch (their traces are off unless a developer asks: none here), and
# those that act only for a few callers: everyone else calls what they replace.
ONLY_FOR = {
    # mm3_building_diagnostics.c, mm3_tree_diagnostics.c, mm3_asset_trace.c, mm3_facade_streams.c, skip_intro.c
    "001A67BA": (), "00162F75": (), "00168A77": (), "00166E01": (), "001681FB": (), "000E1F49": (), "000145DC": (),
    "00162EBA": (), "00162EF3": (), "001F443D": (),
    # menu_mouse.c: the picture painter
    "001C1585": ("001056D3", "0010BF7A", "0010BFE5", "00105410", "001054BE", "001125C8", "0011263F", "0010E000", "0010E03F",
                 "0010E084", "00103AFE", "00103ACE", "0010C2E2", "0010C322", "0010C35E", "001120F3", "00112456"),
    # mm3_dlc_races.c: file name extensions
    "002430FD": ("00103F59", "001E82AC"),
}


def shortcuts(name, body, defined):
    """Work the title does the long way round. defined: the functions there are."""
    if "fp_top()" in body:
        # Truncates the top of the x87 stack to an integer.
        body = FTOL.sub("eax = (uint32_t)RECOMP_FTOL(fp_top()); edx = 0; fp_pop();", body)
    # 4x4 matrix product: three addresses on the stack, which it takes off.
    body = MATRIX.sub(r"ecx = RECOMP_MATRIX(MEM32(\1), MEM32(\1 + 4), MEM32(\1 + 8)); eax = MEM32(\1); "
                      r"edx = MEM32(\1 + 8); \1 = \1 + 12;", body)
    if name == "sub_0001259E":
        # Runs a constructor on every element of an array; mostly the one that does nothing (1260D).
        body, n = re.subn(r"(?m)^(loc_000125A5: ;\n)", r"\1    if (MEM32(esp + 0x10) == 0x0001260Du) { ecx = MEM32(esp + 4) + "
                          r"eax * MEM32(esp + 8); eax = ecx; goto loc_000125BD; }\n", body)
        assert n == 1
    if "sub_00069807_original" in defined:
        # A vertex of the interface: mm3_name_markers.c marks those of names over cars.
        body = VERTEX.sub(r"RECOMP_NAME_SITE(0x\2u, ebx); PUSH32(\1, 0x\2u); RECOMP_ABI_CALL(0x00069807u, sub_00069807_original);", body)
        if name == "sub_00069807_original":
            body, n = re.subn(r"(?m)^    (esp \+= 32; return;)", r"    RECOMP_NAME_VERTEX(esi);\n    \1", body)
            assert n == 1

    def straight(m):
        only = ONLY_FOR.get(m.group(3))
        if only is None or m.group(2) in only or f"sub_{m.group(3)}_original" not in defined:
            return m.group(0)
        return f"PUSH32({m.group(1)}, 0x{m.group(2)}u); RECOMP_ABI_CALL(0x{m.group(3)}u, sub_{m.group(3)}_original);"
    return DIRECT_CALL.sub(straight, body)


class Plan:
    """What is known of the whole program: names converted, their bodies, and the three analyses."""
    __slots__ = ("fast", "bodies", "x87", "frames", "live", "seen", "manual", "hand")


def constant_calls(body, manual, defined):
    """Calls through the dispatch table of an address the text names are direct ones."""
    def direct(m):
        name = "sub_" + m.group(1)
        if manual.get(m.group(1)) != name or name + "_original" in defined:
            return m.group(0)
        return f"RECOMP_ABI_CALL(0x{m.group(1)}u, {name});"
    return CONSTANT_CALL.sub(direct, body)


def lost(frame):
    """The saved registers a function does not give back as it got them: it leaves them in the register file."""
    return sorted(frame.lost)


def fast_call(name, plan):
    """The call of fs_X and what the caller takes from it."""
    live, frame = plan.live[name], plan.frames[name]
    values = [f"gr_{r}" if r != "esp" else "(uint32_t)gr_esp" for r in REGISTERS]
    args = ", ".join(v if r == "esp" or live.reads & BITS[r] else f"RECOMP_NONE({v})" for r, v in zip(REGISTERS, values))
    after = ""
    for r, field in (("eax", "a"), ("ecx", "b"), ("edx", "c")):
        if live.wanted & BITS[r]:
            after += f" gr_{r} = (uint32_t)_r.{field};"
        elif live.writes & BITS[r]:
            after += f" RECOMP_LOST(gr_{r});"
    if frame.keeps and frame.pops is not None:
        after += f" gr_esp += {frame.pops};"
    else:
        after += " gr_esp = (uint32_t)_r.d;"
    for r in lost(frame):
        after += f" gr_{r} = *recomp_p_g_{r};"
    return f"do {{ const RecompRegs _r = RECOMP_FAST_CALL({fast_name(name)}, {args}, gr_base); (void)_r;{after} }} while (0)"


def fast_return(name, plan):
    live = plan.live[name]
    values = ", ".join(f"gr_{r}" if live.wanted & BITS[r] else f"RECOMP_NONE(gr_{r})" for r in ("eax", "ecx", "edx"))
    give = "".join(f"*recomp_p_g_{r} = gr_{r}; " for r in lost(plan.frames[name]))
    return f"{{ {give}return (RecompRegs){{ {values}, (uint32_t)gr_esp }}; }}"


def slow_call(name, infos):
    """A call through the register file, with the callee's x87 arguments on the emulated stack."""
    known = depth.effect(infos, name)
    return f"RECOMP_SLOW_CALL_X87({name}, {known[1]})" if known and known[1] else f"RECOMP_SLOW_CALL({name})"


COMPARE = re.compile(r"g_fp_cmp = RECOMP_FCMP\(")
COMPARE_CC = "g_fp_cc = RECOMP_FCMP_CC(g_fp_cmp);"
STATUS = re.compile(r"^    eax = \(eax & 0xFFFF0000u\) \| \(uint32_t\)\(uint16_t\)\(RECOMP_X87_STATUS_TOP \| g_fp_cc\);")
TESTED = re.compile(r"^    _fa = \(uint32_t\)\(HI8\(eax\)\) & 0xFFu; _fb = \(uint32_t\)\((0x[0-9A-F]+|\d+)u?\) & 0xFFu;")
EAX_SET = re.compile(r"(?<![\w>.])(?:g_)?eax(?: =(?!=)|\+\+|--| [-+*/%&|^]=)|\bSET_\w+\(eax\b|\bPOP32\(\w+, eax\)")
BRANCHES = (("TEST_NZ(_fa, _fb)", lambda v: v != 0), ("TEST_Z(_fa, _fb)", lambda v: v == 0),
            ("(!RECOMP_PARITY8((_fa) & (_fb)))", lambda v: bin(v).count("1") % 2 == 1),
            ("RECOMP_PARITY8((_fa) & (_fb))", lambda v: bin(v).count("1") % 2 == 0))
# What ah holds after a compare: less, greater, equal, one of them not a number.
OUTCOMES = {"L": 0x01, "G": 0x00, "E": 0x40, "U": 0x45}
RELATION = {"": "0", "L": "x87_a < x87_b", "G": "x87_a > x87_b", "E": "x87_a == x87_b", "LE": "x87_a <= x87_b", "GE": "x87_a >= x87_b",
            "LG": "__builtin_islessgreater(x87_a, x87_b)", "LGE": "!__builtin_isunordered(x87_a, x87_b)",
            "U": "__builtin_isunordered(x87_a, x87_b)", "LU": "!(x87_a >= x87_b)", "GU": "!(x87_a <= x87_b)",
            "EU": "!__builtin_islessgreater(x87_a, x87_b)", "LEU": "!(x87_a > x87_b)", "GEU": "!(x87_a < x87_b)",
            "LGU": "x87_a != x87_b", "LGEU": "1"}


def direct_compares(body):
    """A branch on the status word of an x87 compare becomes the comparison itself."""
    lines = body.split("\n")
    stage, mask, found = 0, 0, False
    for n, line in enumerate(lines):
        m = COMPARE.search(line)
        if m:
            end = close(line, m.end() - 1)
            inside, nest, comma = line[m.end():end - 1], 0, 0
            for i, c in enumerate(inside):
                nest += (c == "(") - (c == ")")
                if c == "," and not nest:
                    comma = i
            line = (line[:m.start()] + f"x87_a = {inside[:comma]}; x87_b = {inside[comma + 1:].strip()}; g_fp_cmp = RECOMP_FCMP(x87_a, x87_b)"
                    + line[end:].replace(COMPARE_CC, "g_fp_cc = RECOMP_X87_CC(x87_a, x87_b);", 1))
            lines[n], found, stage = line, True, 1
            continue
        if not stage or not line.strip() or line.lstrip().startswith("#"):
            continue
        if STATUS.match(line):
            stage = 2
            continue
        m = TESTED.match(line)
        if m:
            stage, mask = (3, int(m.group(1), 0)) if stage >= 2 else (0, 0)
            continue
        code = line.split("/*")[0]
        if stage == 3 and code.startswith("    if ("):
            for text, holds in BRANCHES:
                if f"if ({text})" in code:
                    which = "".join(k for k in "LGEU" if holds(OUTCOMES[k] & mask))
                    lines[n] = line.replace(f"if ({text})", f"if ({RELATION[which]})", 1)
                    break
            else:
                stage = 0
            continue
        if stage == 3 and re.search(r"\b_fa = |\b_fb = ", code):
            stage = 2
        if LABEL.match(line) or "sub_" in code or "RECOMP_I" in code or "g_fp_cc" in code or EAX_SET.search(code) or re.search(r"\b(?:mm3|xbox)_", code):
            stage = 0
    if not found:
        return body
    return "    double x87_a = 0, x87_b = 0;\n" + "\n".join(lines)


def without_stale(body, places):
    """Blanks the stores of the frame register that nothing reads."""
    lines = body.split("\n")
    for n, start, end in places:
        lines[n] = lines[n][:start] + " " * (end - start) + lines[n][end:]
    return "\n".join(lines)


def convert(name, plan, voids):
    """The text that replaces 'void name(void) {body}'."""
    fast, infos = plan.fast, plan.x87
    info = infos[name]
    body = direct_compares(depth.rewrite(info, without_stale(plan.bodies[name], plan.live[name].stale), infos))
    body = RETURN_DROPPED.sub(lambda m: m.group(0) if m.group(2) in fast else "PUSH32" + m.group(1), body)
    body = re.sub(r"\bg_fp_control_word = ([^;]+);", r"g_fp_control_word = recomp_x87_control(\1);", body)
    if info.uses:
        body = body.replace("g_fp_control_word", "(*recomp_p_g_fp_control_word)")
    # Lines of the preprocessor (the fp_* helpers) hold no calls, returns or register writes.
    body = host_calls(body, voids)
    body = ABI_CALL.sub(lambda m: fast_call(m.group(1), plan) if m.group(1) in fast
                        else slow_call(m.group(1), infos), body)
    body = DIRECT.sub(lambda m: fast_call(m.group(1), plan) + ";" if m.group(1) in fast
                      else slow_call(m.group(1), infos) + ";", body)
    give = fast_return(name, plan)
    body = RETURN.sub(lambda m: give, body)
    body = ESP_WRITE.sub(lambda m: m.group(0) if ESP_PLAIN.fullmatch(m.group(2))
                         else f"{m.group(1)} = (uint32_t)({m.group(2)});", body)
    body = NEAR.sub(near, body)
    where = {m.group(1): m.start() for m in LABEL.finditer(body)}
    back = {m.group(1) for m in GOTO.finditer(body) if where.get(m.group(1), 1 << 62) <= m.start()}
    body = LABEL.sub(lambda m: m.group(0) + (" RECOMP_LOOP_BARRIER;" if m.group(1) in back else ""), body)
    f = fast_name(name)
    return (f"RECOMP_FAST_ABI RecompRegs {f}(RECOMP_FAST_PARAMS)\n{{\n    RECOMP_FAST_PROLOGUE\n{body}"
            f"    {give}\n}}\n"), wrapper(name, plan)


def wrapper(name, plan):
    """sub_X: the same function for whoever goes through the register file."""
    info, live, f = plan.x87[name], plan.live[name], fast_name(name)
    left = (info.resolved or 0) if info.maybe else info.args + info.net
    after = "".join(f" f->r_{r} = (uint32_t)r.{field};" for r, field in (("eax", "a"), ("ecx", "b"), ("edx", "c"))
                    if live.wanted & BITS[r])
    after += "".join(f" f->r_{r} = _{r};" for r in ("ebx", "esi", "edi", "ebp") if r not in plan.frames[name].lost)
    after += "".join(f" RECOMP_LOST(f->r_{r});" for r in ("eax", "ecx", "edx") if live.writes & ~live.wanted & BITS[r])
    return f"RECOMP_FAST_WRAPPER({name}, {f}, {info.args}, {left},{after})\n"


def analyse(texts, reference=(), hand=(), manual=None, cache=None):
    """The Plan, kept in the file `cache` for the next time with the same inputs."""
    if cache is None:
        return work_out(texts, reference, hand, manual)
    digest = hashlib.sha256()
    for t in [*texts, "", *reference, "", *hand, "", repr(manual), *(load(p) for p in sorted(Path(__file__).parent.glob("mm3_gen_*.py")))]:
        digest.update(t.encode("utf-8", errors="surrogateescape") + b"\0")
    try:
        with open(cache, "rb") as f:
            if f.read(32) == digest.digest():
                return pickle.load(f)
    except (OSError, EOFError, pickle.UnpicklingError, AttributeError):
        pass
    plan = work_out(texts, reference, hand, manual)
    with open(cache, "wb") as f:
        f.write(digest.digest())
        pickle.dump(plan, f, protocol=pickle.HIGHEST_PROTOCOL)
    return plan


def work_out(texts, reference, hand, manual):
    """The Plan. texts: the chunks; reference: chunks as generated, for the functions replaced by hand, whose
    effect their callers need; hand: the sources written by hand; manual: {address: function} of the
    dispatch table's own entries (None: read from `hand`)."""
    plan = Plan()
    bodies, twice = {}, set()
    for t in texts:
        for m in FUNCTION.finditer(t):
            if m.group(1) in bodies:
                twice.add(m.group(1))            # two definitions (one of them weak): left alone
            elif NAME.fullmatch(m.group(1)):
                bodies[m.group(1)] = m.group(2)
    if manual is None:
        manual = {m.group(1): m.group(2) for t in hand for m in MANUAL.finditer(t)}
    plan.manual = manual

    def ready(name, body):
        body = constant_calls(plain(body[len(PROLOGUE):] if body.startswith(PROLOGUE) else body), manual, bodies)
        return shortcuts(name, body, bodies)
    everything = {n: ready(n, b) for n, b in bodies.items()}
    for t in reference:
        for m in FUNCTION.finditer(t):
            name, body = m.group(1), m.group(2)
            if name in everything or name + "_original" in everything or not NAME.fullmatch(name):
                continue
            if "g_fp_" in body:
                local = x87.transform("", body.replace(PROLOGUE, "", 1))
                body = local[len(x87.REDEFINE):-len(x87.RESTORE)] if local else body
            everything[name] = ready(name, body)
    written, named = {}, set()
    for t in hand:
        named.update(re.findall(r"\bsub_[0-9A-F]{8}(?:_original)?\b", t))
        for m in HAND.finditer(t):
            written.setdefault(m.group(1), m.group(2))
    plan.frames = frame_proofs.analyse(everything, written)
    plan.hand = frame_proofs.analyse.hand       # stack bytes the functions written by hand take off, None: not told
    could = {n for n, b in bodies.items() if n not in twice and eligible(n, b)}
    for n in could:
        everything[n] = frame_proofs.rewrite(everything[n], plan.frames[n], plan.frames, could)
    infos = plan.x87 = depth.analyse(everything)
    fast = {n for n in could if not infos[n].why}
    plan.fast = fast - {n for n in fast if depth.rewrite(infos[n], everything[n], infos) is None}
    for n in could - plan.fast:
        named.update(re.findall(r"\bsub_[0-9A-F]{8}(?:_original)?\b", everything[n]))
    for n in twice:
        named.add(n)
    plan.live = liveness.analyse({n: b for n, b in everything.items() if n in bodies}, plan.fast, named,
                                 {n: frame.lost for n, frame in plan.frames.items()})
    plan.bodies, plan.seen = everything, len(bodies)
    return plan


def transform(text, plan, voids):
    """(new text, functions converted) for one chunk."""
    out, last, count = [], 0, 0
    for m in FUNCTION.finditer(text):
        name = m.group(1)
        if name not in plan.fast:
            settled, calls = depth.settle(name, m.group(2), plan.x87)
            if calls:
                out.append(text[last:m.start(2)] + settled)
                last = m.end(2)
            continue
        body, entry = convert(name, plan, voids)
        out.append(text[last:m.start()])
        # The x87 pass's own RECOMP_ABI_CALL comes first; the fast names replace it.
        out.append('#include "mm3_gen_fast_on.h"\n')
        if library(name):
            out.append("#undef RECOMP_MEM_Q\n#define RECOMP_MEM_Q volatile\n")
        out.append(body + '#include "mm3_gen_fast_off.h"\n' + entry)
        last = m.end()
        count += 1
    out.append(text[last:])
    return "".join(out), count


def by_pointer(name, plan):
    """Whether a call through a pointer may reach fs_X: it passes ecx and ebp, and expects the convention."""
    return plan.frames[name].keeps and not plan.live[name].reads & (BITS["eax"] | BITS["edx"] | BITS["ebx"] | BITS["esi"] | BITS["edi"])


def write(path, text):
    data = text.encode("utf-8", errors="surrogateescape")
    if not path.exists() or path.read_bytes() != data:
        path.write_bytes(data)


def load(path):
    with open(path, encoding="utf-8", errors="surrogateescape", newline="") as f:
        return f.read().replace("\r\n", "\n")


def cache_text(path):
    import mm3_gen_register_cache as cache
    return cache.transform(load(path))[0]


def host_voids(texts):
    found = set()
    for t in texts:
        found.update(VOID.findall(t))
    return found


def main():
    folder = Path(sys.argv[1])
    folder.mkdir(parents=True, exist_ok=True)
    sources = [Path(p) for p in sys.argv[2:]]
    x87.PURE = x87.FAST_PURE
    texts = {p: load(p) for p in sources}
    root = Path(__file__).resolve().parents[1]
    voids = host_voids(list(texts.values()) +
                       [load(p) for p in list((root / "src").glob("*.h")) + list((root / "src/mods").glob("*.h")) +
                        list((root / "tools/xboxrecomp/src/kernel").glob("*.h")) +
                        list((root / "tools/xboxrecomp/templates/runtime").glob("*.h"))])
    x87.configure_fast()
    generated = [cache_text(p) for p in sorted((root / "src/recomp/gen").glob("recomp_0*.c"))]
    chunk = re.compile(r"recomp_0\d+\.c|recomp_dispatch\.c")
    hand = [load(p) for p in [*(root / "src").glob("*.c"), *(root / "src/mods").glob("*.c"), *(root / "src/recomp/gen").glob("*.c")]
            if not (p.parent.name == "gen" and chunk.fullmatch(p.name))]
    plan = analyse(list(texts.values()), generated, hand, cache=folder / "plan.pickle")
    x87.PURE = x87.FAST_PURE
    total = 0
    for p, t in texts.items():
        new, count = transform(t, plan, voids)
        total += count
        write(folder / p.name, new)
    names = sorted(plan.fast)
    write(folder / "recomp_fast_funcs.h", "/* Written by scripts/mm3_gen_fast.py. */\n" +
          "".join(f"void {n}(void);\n" for n in sorted(plan.bodies) if n.endswith("_original")) +
          "".join(f"RECOMP_FAST_ABI RecompRegs {fast_name(n)}(RECOMP_FAST_PARAMS);\n" for n in names))
    write(folder / "recomp_fast_table.c",
          "/* Written by scripts/mm3_gen_fast.py: the register-passing body behind each entry. */\n"
          '#include "recomp_funcs.h"\n#include "mm3_gen_fast.h"\n' +
          "".join(f"void {n}(void);\n" for n in names) +
          "const RecompFastEntry recomp_fast_table[] = {\n" +
          "".join(f"    {{ {n}, {fast_name(n)} }},\n" for n in names if by_pointer(n, plan)) +
          "};\nconst unsigned recomp_fast_table_count = sizeof recomp_fast_table / sizeof *recomp_fast_table;\n")
    dropped = sum(len(plan.frames[n].saves) for n in names)
    print(f"mm3_gen_fast: {dropped} register saves left out, {sum(by_pointer(n, plan) for n in names)} functions for calls through pointers")
    print(f"mm3_gen_fast: {total} of {plan.seen} functions pass their registers")


if __name__ == "__main__":
    main()
