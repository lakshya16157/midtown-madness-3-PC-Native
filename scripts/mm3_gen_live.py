"""Which registers each call of the generated functions really hands over, for the whole
program (used by scripts/mm3_gen_fast.py).

    analyse(bodies, fast, outside) -> {name: Live}

Live.reads    registers whose value at entry the function uses, itself or in a callee (EAX..SEH of whole())
Live.needs    those of them it uses, not only hands back to a caller that may
Live.writes   of eax, ecx and edx: those it or a callee may change; a caller keeps the others itself
Live.wanted   of those: the ones some caller uses after it
Live.stale    places in the text of `g_seh_ebp = ...;` that nothing reads

Calls through a pointer follow the standard conventions, as their caller cannot know the callee: it
expects ecx (and edx, when it is one of the kernel's), and gives back eax. Checked over the title:
after such a call no code reads ecx or edx that was not put there, but for results of the kernel,
whose calls go through the register file and give back everything.

fast: the functions that pass registers; a call of any other gets and gives back all of
them. outside: functions code written by hand calls, whose results all count.
"""
import re

# eax, ecx and edx in three parts: bits 0-7, 8-15 and the rest, as code often fills only the first.
EBX, ESI, EDI, EBP, SEH = (1 << i for i in range(3, 8))
EAX, ECX, EDX = (1 << i | 1 << 8 + i | 1 << 11 + i for i in range(3))
OWN_EBP = 1 << 14
RESULTS = EAX | ECX | EDX
GIVEBACK = RESULTS | SEH
ALL = RESULTS | EBX | ESI | EDI | EBP | SEH
BIT = {"eax": EAX, "ecx": ECX, "edx": EDX, "ebx": EBX, "esi": ESI, "edi": EDI, "ebp": OWN_EBP,
       "g_eax": EAX, "g_ecx": ECX, "g_edx": EDX, "g_ebx": EBX, "g_esi": ESI, "g_edi": EDI, "g_ebp": EBP,
       "g_seh_ebp": SEH}
LOW, HIGH, REST = 0x0007, 0x0700, 0x3800         # which bits those parts are
PART = {"LO8": LOW, "HI8": HIGH, "LO16": LOW | HIGH}
NAME = r"(?:g_seh_ebp|(?:g_)?(?:e[a-d]x|e[sd]i|ebp))"
TOKEN = re.compile(
    r"(?P<drop>\bRECOMP_DROP\([^)]*\);)|"
    r"\bRECOMP_GIVEN\((?:g_)?esp, (?P<given>\w+)\);|"
    r"\bPOP32\((?:g_)?esp, (?P<pop>\w+)\);|"
    r"\bSET_(?P<partly>LO8|HI8|LO16)\((?P<part>e[a-d]x), |"
    r"\b(?P<slice>LO8|HI8|LO16)\((?P<of>e[a-d]x)\)|"
    rf"(?<![\w>.])(?P<set>{NAME}) = (?!=)|"
    rf"\b(?P<read>{NAME})\b|"
    r"RECOMP_ABI_CALL\(\s*(?:0x[0-9A-Fa-f]+u?|\w+)\s*,\s*(?P<abi>sub_[0-9A-F]{8}(?:_original)?)\s*\);|"
    r"(?<![\w(])(?P<direct>sub_[0-9A-F]{8}(?:_original)?)\(\);|"
    r"\b(?P<icall>RECOMP_I(?:CALL|TAIL)\w*)\(|\b(?P<host>(?:mm3|xbox|recomp_guest|recomp_debug)_?\w*)\(|"
    r"(?P<ret>\breturn;)|\bgoto (?P<goto>loc_[0-9A-F]{8}\w*);|(?P<end>;)")
LABEL = re.compile(r"(loc_[0-9A-F]{8}\w*): ;")
COMMENT = re.compile(r"/\*.*?\*/")
KERNEL = re.compile(r"(?:_icall_target = |RECOMP_ITAIL\()MEM32\(0x")
CHANGE = re.compile(rf"(?<![\w>.])(?P<r>{NAME})(?: =(?!=)|\+\+|--| (?:[-+*/%&|^]|<<|>>)=)|\bSET_\w+\((?P<p>e[a-d]x)\b|"
                    r"\bPOP32\((?:g_)?esp, (?P<q>\w+)\)|[(,=] ?&(?P<a>e[a-ds][xi]|edi)\b")
CONDITION = re.compile(r"\b(?:if|for|while|else|switch)\b")
USE, CALL, ICALL, HOST, GOTO, RET, MARK, GIVEN, SEHSET, NEVER = range(10)


class Live:
    __slots__ = ("reads", "wanted", "past", "writes", "needs", "stale", "ops")

    def __init__(self):
        self.reads = self.wanted = self.past = self.writes = self.needs = 0
        self.stale, self.ops = set(), []


def blank(m):
    return " " * len(m.group(0))


def parse(body, fast):
    """[(kind, value, conditional, place)] in the order of execution, and the registers written."""
    out, writes = [], 0
    gen = kill = 0
    level = []                      # for each open brace: whether it is conditional

    def flush():
        nonlocal gen, kill
        if gen or kill:
            out.append((USE, (gen, kill), False, None))
        gen = kill = 0
    for number, text in enumerate(body.split("\n")):
        if text.lstrip().startswith("#"):
            continue
        line = COMMENT.sub(blank, text) if "/*" in text else text
        m = LABEL.match(line)
        if m:
            flush()
            out.append((MARK, m.group(1), False, None))
            continue
        here = bool(CONDITION.search(line))
        conditional = here or any(level)
        pending, calls = [], []
        never = "RECOMP_ITAIL(_jt)" in line
        for t in CHANGE.finditer(line):
            writes |= BIT.get(t[t.lastgroup], 0)
        for t in TOKEN.finditer(line):
            kind, value = t.lastgroup, t.group(t.lastgroup)
            if kind == "read":
                gen |= BIT[value] & ~kill
            elif t["slice"]:
                r = t["of"]
                gen |= BIT[r] & (PART[t["slice"]] if r != "ebx" else -1) & ~kill
            elif t["partly"]:
                r = t["part"]
                if r == "ebx":
                    gen |= EBX & ~kill
                elif not conditional:
                    pending.append((r, t.start(), PART[t["partly"]]))
            elif kind == "set":
                if not conditional:
                    pending.append((value, t.start(), -1))
            elif kind == "end":
                if calls:                               # after their arguments
                    flush()
                    out += calls
                    calls = []
                for value, at, part in pending:
                    if value == "g_seh_ebp":
                        flush()
                        out.append((SEHSET, SEH, False, (number, at, t.end())))
                    else:
                        kill |= BIT[value] & part
                pending = []
            elif kind == "pop":
                if not conditional:
                    kill |= BIT.get(value, 0)
            elif kind == "given":
                flush()
                out.append((GIVEN, BIT[value], conditional, None))
            elif kind == "drop":
                pass
            else:
                if kind == "icall":
                    calls.append((NEVER if never else ICALL, bool(KERNEL.search(line)), conditional, None))
                    continue
                if kind == "host":
                    calls.append((HOST, None, conditional, None))
                    continue
                flush()
                if kind in ("abi", "direct"):
                    out.append((CALL if value in fast else HOST, value, conditional, None))
                elif kind == "goto":
                    out.append((GOTO, value, conditional, None))
                elif kind == "ret":
                    out.append((NEVER if never else RET, None, conditional, None))
        if calls:
            flush()
            out += calls
        for c in line:
            if c == "{":
                level.append(here)
            elif c == "}" and level:
                level.pop()
    flush()
    return out, writes & GIVEBACK


ENTRY = {OWN_EBP: EBP}
PAST = 16                       # place of the registers a function returns as it got them
PLANES = 1 | 1 << PAST
def flow(ops, infos, wanted, record=None):
    """(registers read at entry, stale places). wanted: what the
    returns are taken to need. record(callee, registers live after it)."""
    at, stale = {}, set()
    while True:
        changed, entry, stale, now = False, 0, set(), wanted
        for kind, value, conditional, place in reversed(ops):
            if kind == USE:
                now = now & ~(value[1] * PLANES) | value[0]
            elif kind == CALL:
                g = infos[value]
                if record:
                    record(value, now & g.writes)
                before = now & ~(g.writes * PLANES) | g.reads | now & (g.past & g.writes) * PLANES
                now = before | now if conditional else before
            elif kind == ICALL:
                before = now & ~(GIVEBACK * PLANES) | (ECX | EDX if value else ECX)
                now = before | now if conditional else before
            elif kind == HOST:
                now |= ALL
            elif kind == GOTO:
                now = at.get(value, 0) | (now if conditional else 0)
            elif kind == RET:
                now = wanted | (now if conditional else 0)
            elif kind == NEVER:
                if not conditional:
                    now = 0
            elif kind == MARK:
                if now & ~at.get(value, 0):
                    at[value] = at.get(value, 0) | now
                    changed = True
            elif kind == GIVEN:
                if now & value * PLANES:
                    entry |= ENTRY.get(value, value)
                if not conditional:
                    now &= ~(value * PLANES)
            elif kind == SEHSET:
                if not now & SEH * PLANES:
                    stale.add(place)
                now &= ~(SEH * PLANES)
        if not changed:
            return now | entry, stale


def whole(bits):
    """One bit for each register: eax ecx edx ebx esi edi ebp g_seh_ebp."""
    return (bits | bits >> 8 | bits >> 11) & 7 | bits & 0xF8


def analyse(bodies, fast, outside=(), gives=None):
    """gives: {name: registers of ebx, esi, edi and ebp it does not give back as it got them}. Whatever is in
    those when it returns, its caller gets."""
    gives = {n: sum(BIT[r] if r != "ebp" else EBP for r in regs) for n, regs in (gives or {}).items() if regs}
    infos = {n: Live() for n in bodies if n in fast}
    callers, forced = {}, {n for n in outside if n in infos}
    for n, body in bodies.items():
        if n not in fast:
            forced.update(c for c in re.findall(r"\bsub_[0-9A-F]{8}(?:_original)?", body) if c in infos)
            continue
        infos[n].ops, infos[n].writes = parse(body, fast)
        for kind, value, _, _ in infos[n].ops:
            if kind == CALL:
                callers.setdefault(value, set()).add(n)
            elif kind in (ICALL, HOST):
                infos[n].writes = GIVEBACK
    todo = set(infos)
    while todo:
        again = set()
        for n in todo:
            for c in callers.get(n, ()):
                if infos[n].writes & ~infos[c].writes:
                    infos[c].writes |= infos[n].writes
                    again.add(c)
        todo = again
    # Callees first: what each reads, and what it hands from entry to return.
    todo = set(infos)
    low = (1 << PAST) - 1
    while todo:
        again = set()
        for n in sorted(todo, reverse=True):
            f = infos[n]
            top, _ = flow(f.ops, infos, GIVEBACK << PAST | gives.get(n, 0))
            reads, past = top & low, top >> PAST & GIVEBACK
            if reads & ~f.reads or past & ~f.past:
                f.reads |= reads
                f.past |= past
                again |= callers.get(n, set())
        todo = again
    # Then callers first: which results are used. What a pointer may reach gives back eax.
    for n in forced:
        infos[n].wanted = GIVEBACK          # but f.writes says which it gives
    for f in infos.values():
        f.wanted |= EAX
    todo = set(infos)
    while todo:
        again = set()

        def record(callee, live):
            g = infos[callee]
            if live & ~g.wanted:
                g.wanted |= live
                again.add(callee)
        for n in sorted(todo):
            f = infos[n]
            _, f.stale = flow(f.ops, infos, f.wanted | gives.get(n, 0), record)
        todo = again
    for f in infos.values():
        f.ops, f.needs = None, whole(f.reads)
        f.reads, f.wanted = whole(f.reads | f.past & f.wanted), whole(f.wanted & f.writes)
        f.writes = whole(f.writes)
    return infos
