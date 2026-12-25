"""What each generated function does with the guest's stack and saved registers, worked out
for the whole program (used by scripts/mm3_gen_fast.py).

By convention a function gives ebx, esi, edi and ebp back as it got them and returns with
the stack where its arguments ended. When that is so, a caller can keep those registers in
its own host registers across the call and work out the stack pointer itself; only eax, ecx
and edx come back. Not every function keeps to it (link-time code generation, exception
frames, pieces of one function reached by jumps), so each is followed from entry to return:

    analyse(functions) -> {name: Frame}

Frame.keeps      ebx, esi, edi, ebp and the stack are given back
Frame.pops       bytes the return takes off the stack, its address included; None when it
                 differs or is a callee's to say
Frame.own        looks at its own return address
Frame.inherits   reads g_seh_ebp, the frame of whoever called it, or passes it on
Frame.sites      {return address: bytes a call through a pointer took off}
Frame.why        why not
Frame.saves      places in the text of pushes whose only use is to give a register back
Frame.restores   places of the pops that give one back, proven to be its value at entry

rewrite(body, frame, frames) writes those as RECOMP_DROP and RECOMP_GIVEN, and as
RECOMP_DROP_RET the return address pushed for a function that does not look at it.

Where the stack is after a call through a pointer is not known: the callee may take its
arguments off or leave them. It is taken to have, unless the code right after it takes them
off, and a way that meets it with another stack or a saved register popped from another
place further on, which compiled code never does, says otherwise.
"""
import itertools
import re

SAVED = ("ebx", "esi", "edi", "ebp")
REG = r"(?:e[a-d]x|e[sd]i|e[sb]p)"
NUM = r"(?:0x[0-9A-Fa-f]+|\d+)"
ADDR = rf"(?:g_)?(?P<{{0}}r>{REG})(?: (?P<{{0}}s>[-+]) (?P<{{0}}n>-?{NUM})u?)?"
TOKEN = re.compile(
    r"\bPUSH32\((?:g_)?esp, (?P<push>(?:[^()]|\((?:[^()]|\((?:[^()]|\([^()]*\))*\))*\))*)\);|"
    r"\bPOP32\((?:g_)?esp, (?:g_)?(?P<pop>\w+)\);|"
    r"\b(?:g_)?(?P<inc>esp|ebx|esi|edi|ebp)(?P<incop> \+= | -= |\+\+|--)(?P<incby>[^;]*);|"
    r"(?<![\w>.])(?P<set>e[a-d]x|e[sd]i|e[sb]p) = (?P<value>[^;]*);|"
    r"\bSET_(?:LO|HI)(?:8|16)\((?P<part>e[a-d]x|e[sd]i|e[sb]p),|"
    r"\b(?P<store>S?MEM(?:8|16|32|64|F|D))\((?P<at>(?:[^()]|\((?:[^()]|\([^()]*\))*\))*)\) = (?P<what>[^;]*);|"
    r"\b(?P<wide>\w*STORE\w*)\((?P<wideat>[^,;]*),|"
    r"RECOMP_ABI_CALL\(\s*(?:0x[0-9A-Fa-f]+u?|\w+)\s*,\s*(?P<abi>sub_[0-9A-F]{8}(?:_original)?)\s*\)|"
    r"(?<![\w(])(?P<direct>sub_[0-9A-F]{8}(?:_original)?)\(\);|"
    r"\b(?P<icall>RECOMP_ICALL\w*)\(|\b(?P<itail>RECOMP_ITAIL)\(|"
    r"(?P<ret>\breturn;)|\bgoto (?P<goto>loc_[0-9A-F]{8}\w*);")
LABEL = re.compile(r"(loc_[0-9A-F]{8}\w*): ;")
PLAIN = re.compile(ADDR.format("a"))
LOAD = re.compile(r"MEM32\(" + ADDR.format("a") + r"\)")
READ = re.compile(r"\bS?MEM(?P<w>8|16|32|64|F|D)\(" + ADDR.format("a") + r"\)")
CONST = re.compile(rf"({NUM})u?")
COMMENT = re.compile(r"/\*.*?\*/")
WIDTH = {"8": 1, "16": 2, "32": 4, "64": 8, "F": 4, "D": 8}
CHKSTK, EH_PROLOG, THROW = "sub_000957D0", "sub_00097AA4", "sub_00097AC3"
SEH_PROLOG, SEH_EPILOG = "sub_00094FC0", "sub_00094FFB"


class Frame:
    __slots__ = ("name", "ops", "keeps", "pops", "own", "inherits", "sites", "why", "lost", "local", "reads_seh", "sets_seh", "calls", "indirect", "tails", "never", "saves", "restores", "fixed", "tried", "odd")

    def __init__(self, name):
        self.name, self.keeps, self.pops, self.own, self.inherits = name, True, None, False, False
        self.sites, self.why, self.lost = {}, "", frozenset()
        self.saves, self.restores = {}, {}


def number(sign, text):
    value = int(text, 0) if text else 0
    return -value if sign == "-" else value


def blank(m):
    return " " * len(m.group(0))


def parse(body):
    """[(label, tokens, conditional, loads)] for the lines that matter."""
    out = []
    for number_, text in enumerate(body.split("\n")):
        line = COMMENT.sub(blank, text)
        if line.lstrip().startswith("#"):
            continue
        m = LABEL.match(line)
        toks = []
        for t in TOKEN.finditer(line):
            kind = t.lastgroup
            g = t.groupdict()
            if g["push"] is not None:
                toks.append(("push", g["push"].strip(), (number_, *t.span())))
            elif g["pop"]:
                toks.append(("pop", g["pop"], (number_, *t.span())))
            elif g["inc"]:
                by = CONST.fullmatch(g["incby"].strip()) if g["incby"] else None
                amount = 1 if g["incop"] in ("++", "--") else int(by.group(1), 0) if by else None
                toks.append(("inc", g["inc"], None if amount is None else -amount if "-" in g["incop"] else amount))
            elif g["set"]:
                toks.append(("set", g["set"], g["value"].strip()))
            elif g["part"]:
                toks.append(("part", g["part"]))
            elif g["store"]:
                toks.append(("store", g["store"].lstrip("S")[3:], g["at"], g["what"].strip()))
            elif g["wide"]:
                toks.append(("store", "wide", g["wideat"], ""))
            elif g["abi"] or g["direct"]:
                toks.append(("call", g["abi"] or g["direct"]))
            elif g["icall"]:
                toks.append(("icall", g["icall"].endswith("_CC")))
            elif g["itail"]:
                toks.append(("itail",))
            elif g["ret"]:
                toks.append(("ret",))
            elif g["goto"]:
                toks.append(("goto", g["goto"]))
            del kind
        loads = [(r["ar"], number(r["as"], r["an"]), WIDTH[r["w"]]) for r in READ.finditer(line) if r["ar"] in ("esp", "ebp", "ebx", "esi", "edi")]
        toks = [t for t in toks if not (t[0] in ("set", "part") and t[1] in ("ecx", "edx"))]
        if "RECOMP_ITAIL(_jt)" in line:                    # a jump table's default, which nothing reaches
            toks = [("never",)]
        if m or toks or loads:
            conditional = bool(re.search(r"\bif \(|\bfor \(|\bwhile \(", line))
            out.append((m.group(1) if m else None, toks, conditional, loads))
    return out


TRACE = None


OTHER = ("X",)              # a place in the frame that holds something pushed, no register's value at entry


class Weird(Exception):
    pass


class State:
    """regs: what each register holds: ("E", r) its value at entry, ("P", base, offset) a place in the
    frame (offset None: somewhere there), ("C", n) a constant, None anything. Base 0 is the stack at entry."""
    __slots__ = ("regs", "slots", "open", "tags", "after")

    def __init__(self, regs, slots, open_, tags, after=None):
        # tags: {place: pushes that saved a register there}; open: (site, bytes) of the last call through a
        # pointer, while its stack is a guess; after: where that put the stack.
        self.regs, self.slots, self.open, self.tags, self.after = regs, slots, open_, tags, after

    def copy(self):
        return State(dict(self.regs), dict(self.slots), self.open, dict(self.tags), self.after)

    def merge(self, other, bad, odd, where):
        """Whether this changed. bad: gets the saves only one of the two ways has; odd: `where`, if their
        stacks differ."""
        changed = False
        a, b = self.regs["esp"], other.regs["esp"]
        if a != b and (a is None or b is None or a[1] == b[1]):
            odd.add(where)
        if self.tags != other.tags:
            for k in set(self.tags) | set(other.tags):
                a, b = self.tags.get(k), other.tags.get(k)
                if a is None or b is None:
                    bad |= a or b
                    if a:
                        del self.tags[k]
                        changed = True
                elif not b <= a:
                    self.tags[k] = a | b
                    changed = True
        for r, v in self.regs.items():
            o = other.regs[r]
            if v == o or v is None:
                continue
            new = None
            if o is not None and v[0] == "P" and o[0] == "P" and v[1] == o[1]:
                new = ("P", v[1], None)
            if new != v:
                self.regs[r] = new
                changed = True
        for k in [k for k, v in self.slots.items() if other.slots.get(k) != v]:
            del self.slots[k]
            changed = True
        if other.open and not self.open:
            self.open = other.open
            changed = True
        return changed


def follow(frame, look, fixed=None):
    """Fill in keeps, own, sites. look(name) -> (keeps, pops, lost registers, stack known).
    fixed: {site: bytes it takes off}, to try; without, they are worked out along the way."""
    odd = frame.odd = set()                                # places that do not fit together
    states = {}
    sites, own = {}, False
    bad, paired, given, taken = set(), set(), {}, set()
    lost, problem = set(), ""
    start = State({"eax": None, "esp": ("P", 0, 0), **{r: ("E", r) for r in SAVED}}, {}, None, {})
    lines = frame.ops

    def place(state, text):
        m = PLAIN.fullmatch(text.strip())
        if not m:
            return None
        v = state.regs.get(m["ar"])
        if v is None or v[0] != "P":
            return None
        return ("P", v[1], None if v[2] is None else v[2] + number(m["as"], m["an"]))

    def value(state, text):
        p = place(state, text)
        if p:
            return p
        m = PLAIN.fullmatch(text)
        if m and not m["an"]:
            return state.regs.get(m["ar"])
        m = LOAD.fullmatch(text)
        if m:
            p = place(state, text[6:-1])
            v = state.slots.get(p[1:]) if p and p[2] is not None else None
            return None if v == OTHER else v
        m = CONST.fullmatch(text)
        if m:
            return ("C", int(m.group(1), 0))
        return None

    def write(state, at, width):
        p = place(state, at)
        if p and p[2] is not None:
            for k in [k for k in state.slots if k[0] == p[1] and p[2] - 4 < k[1] < p[2] + width]:
                del state.slots[k]
            touch(state, p[1], p[2], width)

    def touch(state, base, offset, width):
        for k in [k for k in state.tags if k[0] == base and offset - 4 < k[1] < offset + width]:
            bad.update(state.tags.pop(k))

    def below(state):
        """Saves the stack pointer has passed without a pop."""
        esp = state.regs["esp"]
        if esp and esp[2] is not None and state.tags:
            for k in [k for k in state.tags if k[0] == esp[1] and k[1] < esp[2]]:
                bad.update(state.tags.pop(k))

    def left(state):
        """The code after a call through a pointer takes the arguments off itself."""
        esp = state.regs["esp"]
        if state.open and state.open[1] and esp and esp[2] is not None and state.after == esp:
            at, took = state.open
            sites[at] = 0
            state.open = (at, 0)
            state.regs["esp"] = ("P", esp[1], esp[2] - took)

    def settle(state, offset):
        """The stack is at `offset` for certain: the last call through a pointer took off the difference."""
        esp = state.regs["esp"]
        if fixed is not None:
            odd.add(("settle", offset))
        if state.open and esp[2] is not None:
            site, took = state.open
            sites[site] = max(0, took + offset - esp[2])
        state.regs["esp"] = ("P", esp[1], offset)
        state.open = None

    for _ in range(12):
        changed = False
        state = start.copy()
        entering = True
        for label, toks, conditional, loads in lines:
            if label:
                entering = False
                known = states.get(label)
                if known is None:
                    if state is None:
                        continue
                    states[label] = state.copy()
                    changed = True
                elif state is not None and known.merge(state, bad, odd, label):
                    changed = True
                state = states[label].copy()
            if state is None:
                continue
            for r, off, width in loads:
                v = state.regs.get(r)
                if v and v[0] == "P" and v[1] == 0:
                    # Somewhere above an unknown place: the frame's own arguments and variables, not the address.
                    if v[2] is not None and -width < v[2] + off < 4:
                        own = True
                if v and v[0] == "P" and v[2] is not None and state.tags:
                    touch(state, v[1], v[2] + off, width)
            before = state.copy() if conditional else None
            jumped = False
            for i, t in enumerate(toks):
                kind = t[0]
                if state.tags:
                    below(state)
                esp = state.regs["esp"]
                if kind == "push":
                    if esp is None:
                        raise Weird("pushes on an unknown stack")
                    v = value(state, t[1])
                    if esp[2] is not None:
                        off = esp[2] - 4
                        state.slots.pop((esp[1], off), None)
                        bad.update(state.tags.pop((esp[1], off), ()))
                        if v is not None and v[0] == "E":
                            state.slots[esp[1], off] = v
                            if t[1] == v[1]:
                                state.tags[esp[1], off] = frozenset((t[2],))
                                taken.add(t[2])
                        else:
                            state.slots[esp[1], off] = OTHER
                        state.regs["esp"] = ("P", esp[1], off)
                elif kind == "pop":
                    r = t[1]
                    if esp is None:
                        raise Weird("pops an unknown stack")
                    if r == "ecx":
                        left(state)
                        esp = state.regs["esp"]
                    base, off = esp[1:]
                    got = state.slots.get((base, off)) if off is not None else None
                    if r in SAVED and got is None and (off is None or state.open or fixed is not None):
                        spots = [o for (b, o), v in state.slots.items() if b == base and v == ("E", r)]
                        if spots:
                            off = min(spots)
                            settle(state, off)
                            got = ("E", r)
                    tag = state.tags.pop((base, off), None) if off is not None else None
                    proven = r in SAVED and got == ("E", r) and tag is not None
                    given[t[2]] = r if proven and given.get(t[2], r) else ""
                    if proven:
                        # A register pushed and popped unchanged could be an argument.
                        if state.regs[r] != ("E", r):
                            paired.update(tag)
                    elif tag:
                        bad.update(tag)
                    if r in state.regs:
                        state.regs[r] = None if got == OTHER else got
                    if r != "esp":
                        state.regs["esp"] = ("P", base, None if off is None else off + 4)
                    else:
                        state.regs["esp"] = None
                elif kind == "inc":
                    r, by = t[1], t[2]
                    if r == "esp" and i + 1 < len(toks) and toks[i + 1][0] == "ret":
                        if esp is None or esp[1] != 0:
                            raise Weird("returns on an unknown stack")
                        if esp[2] != 0:
                            if esp[2] is not None and not state.open and fixed is None:
                                raise Weird(f"returns with the stack at {esp[2]}")
                            settle(state, 0)
                        continue
                    if r == "esp" and by and by > 0:
                        left(state)
                    v = state.regs[r]
                    if v is not None:
                        state.regs[r] = ("P", v[1], None if v[2] is None or by is None else v[2] + by) if v[0] == "P" and by is not None else None
                elif kind == "set":
                    r, text = t[1], t[2]
                    if r == "ebp" and text in ("g_ebp", "g_seh_ebp"):
                        if entering:
                            state.regs["ebp"] = ("E", "ebp")
                        elif text == "g_ebp":
                            state.regs["ebp"] = None
                        continue                        # read back after __EH_prolog, which is modelled below
                    m = re.fullmatch(r"esp & 0x([0-9A-F]+)u?", text) if r == "esp" else None
                    if m:
                        state.regs["esp"] = ("P", ("aligned", id(toks)), 0)
                        continue
                    if r == "esp" and re.match(r"(?:g_)?esp \+ ", text):
                        left(state)
                    v = value(state, text)
                    if r == "esp":
                        if v is None or v[0] != "P":
                            v = None
                        elif v[2] is not None and not text.startswith("esp"):
                            state.open = None           # certain again
                    state.regs[r] = v if v is None or v[0] != "C" or r == "eax" else None
                elif kind == "part":
                    state.regs[t[1]] = None
                elif kind == "store":
                    p = place(state, t[2])
                    write(state, t[2], WIDTH.get(t[1], 16))
                    if p and p[2] is not None and t[1] == "32":
                        v = value(state, t[3])
                        if v is not None and v[0] == "E":
                            state.slots[p[1:]] = v
                elif kind == "call":
                    after = toks[i + 1][0] if i + 1 < len(toks) else ""
                    _, pops, gone, known = look(t[1])
                    if after == "ret":                      # a jump to another function, which returns for this one
                        if esp is None or esp[1] != 0:
                            raise Weird("jumps away on an unknown stack")
                        if esp[2] != 0:
                            if esp[2] is not None and not state.open and fixed is None:
                                raise Weird(f"jumps away with the stack at {esp[2]}")
                            settle(state, 0)
                        if not known:
                            raise Weird(f"jumps to {t[1]}")
                        for r in gone:
                            state.regs[r] = None
                        continue
                    if t[1] == THROW or known == "never":
                        jumped = True
                        break
                    if t[1] == EH_PROLOG:
                        # push -1, the handler and fs:[0]; the caller's ebp goes where the return address was.
                        if esp is None or esp[2] is None:
                            raise Weird("an exception frame on an unknown stack")
                        state.slots.pop((esp[1], esp[2]), None)
                        if state.regs["ebp"] and state.regs["ebp"][0] == "E":
                            state.slots[esp[1], esp[2]] = state.regs["ebp"]
                        state.regs["ebp"] = ("P", esp[1], esp[2])
                        state.regs["esp"] = ("P", esp[1], esp[2] - 12)
                        state.regs["eax"] = None
                        continue
                    if t[1] == SEH_PROLOG:
                        # push size, push scope table, call: ebp goes where the size was, the variables and
                        # ebx, esi, edi below.
                        if esp is None or esp[2] is None:
                            raise Weird("an exception frame on an unknown stack")
                        at = esp[2] + 8
                        for k in [k for k in state.slots if k[0] == esp[1] and k[1] < at + 4]:
                            del state.slots[k]
                        for r in ("ebx", "esi", "edi"):
                            state.slots.pop(("seh", r), None)
                            if state.regs[r] == ("E", r):
                                state.slots["seh", r] = ("E", r)
                        if state.regs["ebp"] == ("E", "ebp"):
                            state.slots[esp[1], at] = ("E", "ebp")
                        state.regs["ebp"] = ("P", esp[1], at)
                        state.regs["esp"] = ("P", ("seh", id(toks)), 0)
                        state.regs["eax"] = None
                        state.open = None
                        continue
                    if t[1] == SEH_EPILOG:
                        ebp = state.regs["ebp"]
                        if ebp is None or ebp[0] != "P" or ebp[2] is None:
                            raise Weird("ends an exception frame it does not have")
                        for r in ("ebx", "esi", "edi"):
                            state.regs[r] = state.slots.get(("seh", r))
                        state.regs["ebp"] = state.slots.get((ebp[1], ebp[2]))
                        if state.regs["ebp"] == OTHER:
                            state.regs["ebp"] = None
                        state.regs["esp"] = ("P", ebp[1], ebp[2] + 4)
                        state.open = None
                        continue
                    if t[1] == CHKSTK:
                        eax = state.regs["eax"]
                        if esp and esp[2] is not None and eax and eax[0] == "C":
                            state.regs["esp"] = ("P", esp[1], esp[2] + 4 - eax[1])
                        elif esp:
                            state.regs["esp"] = ("P", ("chkstk", id(toks)), 0)
                        continue
                    if not known or esp is None:
                        raise Weird(f"calls {t[1]}")
                    for r in gone:
                        state.regs[r] = None
                    state.regs["eax"] = None
                    pushed = [x for x in toks[:i] if x[0] == "push"]
                    site = CONST.fullmatch(pushed[-1][1]) if pushed else None
                    if pops is None and site:
                        # Not known: like a call through a pointer.
                        at = int(site.group(1), 0)
                        if esp[2] is None:
                            sites.setdefault(at, 0)
                            continue
                        state.open = (at, (fixed or frame.sites).get(at, 0))
                        sites.setdefault(*state.open)
                        state.regs["esp"] = ("P", esp[1], esp[2] + 4 + state.open[1])
                        state.after = state.regs["esp"]
                        if fixed is not None:
                            state.open = None
                        continue
                    state.regs["esp"] = ("P", esp[1], None if pops is None or esp[2] is None else esp[2] + pops)
                elif kind == "icall":
                    if esp is None:
                        raise Weird("calls on an unknown stack")
                    state.regs["eax"] = None
                    pushed = [x for x in toks[:i] if x[0] == "push"]
                    site = CONST.fullmatch(pushed[-1][1]) if pushed else None
                    args = frame.sites.get(int(site.group(1), 0), 0) if site else 0
                    if fixed is not None and site:
                        args = fixed.get(int(site.group(1), 0), 0)
                    elif t[1]:
                        args = 0
                    elif args and esp[2] is not None:
                        # Registers saved just before the first argument are none.
                        while args and (esp[1], esp[2] + args) in state.tags:
                            args -= 4
                    state.regs["esp"] = ("P", esp[1], None if esp[2] is None else esp[2] + 4 + args)
                    if site:
                        state.open = (int(site.group(1), 0), args)
                        sites.setdefault(state.open[0], args)
                    else:
                        state.open = (0, args)
                    state.after = state.regs["esp"]
                    if fixed is not None:
                        state.open = None
                elif kind == "never":
                    jumped = True
                    break
                elif kind == "itail":
                    if esp is None or esp[1] != 0:
                        raise Weird("jumps away on an unknown stack")
                    if esp[2] != 0:
                        if esp[2] is not None and not state.open and fixed is None:
                            raise Weird(f"jumps away with the stack at {esp[2]}")
                        settle(state, 0)
                elif kind == "goto":
                    known = states.get(t[1])
                    if known is None:
                        states[t[1]] = state.copy()
                        changed = True
                    elif known.merge(state, bad, odd, t[1]):
                        changed = True
                    jumped = True
                elif kind == "ret":
                    for r in SAVED:
                        if state.regs[r] != ("E", r):
                            lost.add(r)
                            if TRACE is not None:
                                TRACE.append((r, state.regs["esp"], dict(state.slots)))
                    for v in state.tags.values():
                        bad.update(v)
                    jumped = True
            if jumped:
                state = before
            elif before is not None and state is not None:
                state.merge(before, bad, odd, id(toks))
        if state is not None:                               # the end of the text is a return
            for r in SAVED:
                if state.regs[r] != ("E", r):
                    lost.add(r)
        if not changed:
            break
    else:
        problem = "does not settle"
    frame.saves = {at: True for at in paired - bad}
    frame.restores = {at: r for at, r in given.items() if r}
    return frozenset(lost), own, sites, problem


def fit(frame, look):
    """follow(), and where what it worked out along the way does not fit together, a search for what does."""
    if frame.fixed:
        return follow(frame, look, frame.fixed)
    weird = None
    try:
        found = follow(frame, look)
        sites = found[2]
    except Weird as e:
        weird, sites = e, dict(frame.sites)
    if not weird and not frame.odd and not found[0] and sites and not frame.tried:
        # What it says of each call must also hold for all of them at once.
        saves, restores = frame.saves, frame.restores
        try:
            again = follow(frame, look, dict(sites))
        except Weird:
            again = None
        if again and not frame.odd and not again[0]:
            frame.fixed = dict(sites)
            return again
        frame.saves, frame.restores = saves, restores
        doubt = True
    else:
        doubt = False
    if frame.tried or not sites or not (weird or frame.odd or found[0] or doubt):
        if weird:
            raise weird
        if frame.tried == "doubt" and not frame.odd:
            frame.odd = {"the calls through pointers"}
        return found
    first = 100000 if weird else 100 * len(frame.odd) + len(found[0]) + 50 * doubt
    saves, restores, odd = getattr(frame, "saves", {}), getattr(frame, "restores", {}), set(frame.odd)

    budget = 400000 // (len(frame.ops) + 20)               # lines looked at, for the longest functions

    def score(fixed):
        nonlocal budget
        budget -= 1
        if budget < 0:
            return 100001
        try:
            lost = follow(frame, look, fixed)[0]
        except Weird:
            return 100000
        # A function also gives its caller's registers back.
        return 100 * len(frame.odd) + len(lost)
    choices = {}
    for at, now in sites.items():
        most = frame.sites.get(at, 0)
        # Nothing says how many a function called by name gets.
        more = range(4, 68, 4) if at not in frame.sites else (most + 4, most + 8, most + 12)
        choices[at] = list(dict.fromkeys([now, most, 0, *more, *range(most - 4, 0, -4)]))
    total = 1
    for c in choices.values():
        total *= len(c)
    best, least = dict(sites), score(sites)
    if total <= 300:
        for combination in itertools.product(*choices.values()):
            if not least:
                break
            fixed = dict(zip(choices, combination))
            n = score(fixed)
            if n < least:
                best, least = fixed, n
    else:
        for _ in range(3):
            was = least
            for at in choices:
                for c in choices[at]:
                    if least and c != best[at]:
                        n = score({**best, at: c})
                        if n < least:
                            best, least = {**best, at: c}, n
            if not least or least == was:
                break
    fit.count[0 if not least else 1 if least < first else 2] += 1
    if least:
        fit.failed.append((frame.name, least, len(sites)))
    if least < first:
        frame.fixed = best
        return follow(frame, look, best)
    frame.tried = "doubt" if doubt else True
    frame.saves, frame.restores = saves, restores
    frame.odd = odd or ({"the calls through pointers"} if doubt else set())
    if weird:
        raise weird
    return found


fit.count, fit.failed = [0, 0, 0], []
BLOCK = re.compile(r"\{ uint32_t _icall_esp = g_esp;")


ADDRESS = re.compile(r"\bPUSH32\((?:g_)?esp, 0x([0-9A-F]{8})u\);")


def arguments(body):
    """{return address of a call through a pointer: bytes pushed for it}."""
    # The generator opens a block at the first argument's push; the return address is the last push.
    counts, inside = {}, None
    for text in body.split("\n"):
        line = COMMENT.sub("", text)
        if BLOCK.search(line):
            inside = 0
        n = len(re.findall(r"\bPUSH32\(", line))
        if inside is not None:
            inside += n
        site = ADDRESS.findall(line)
        if site and re.search(r"\bRECOMP_(?:ICALL\w*|ABI_CALL)\(", line):
            if inside:
                counts[int(site[-1], 16)] = (inside - 1) * 4
            inside = None
    return counts


def name_is_code(f):
    """Ends in a throw or a jump table, not at the end of its text by accident."""
    return any(t[0] == "never" or t[0] == "call" for _, toks, _, _ in f.ops for t in toks)


LOOKS = re.compile(r"\bg_ebp \+ 4\b")
HAND_POPS = re.compile(r"\bg_esp \+= (0x[0-9A-Fa-f]+|\d+)u?;")


def analyse(functions, hand=None):
    """functions: {name: body as generated}. hand: {name: text} of functions written by hand; they are taken
    to follow the conventions, as what they replace did."""
    analyse.hand = taken_off = {}
    hand = {n: t for n, t in (hand or {}).items() if n not in functions}
    looking = {n for n, t in hand.items() if LOOKS.search(t)}
    for n, t in hand.items():
        amounts = {int(x, 0) for x in HAND_POPS.findall(t)}
        taken_off[n] = amounts.pop() if len(amounts) == 1 else None
    frames = {}
    for name, body in functions.items():
        f = Frame(name)
        f.ops = parse(body)
        f.sites = arguments(body)
        f.fixed, f.tried, f.odd = None, False, set()
        f.local = "entry" if re.search(r"\bebp = g_(?:seh_)?ebp;", body.split("loc_", 1)[0]) else ""
        f.reads_seh = bool(re.search(r"\bebp = g_seh_ebp;", body))
        f.sets_seh = bool(re.search(r"\bg_seh_ebp = ", body))
        f.calls = {t[1] for _, toks, _, _ in f.ops for t in toks if t[0] == "call"}
        f.indirect = any(t[0] in ("icall", "itail") for _, toks, _, _ in f.ops for t in toks) or bool(re.search(r"\b(?:mm3|xbox)_\w+\(", body))
        frames[name] = f

    def find(name):
        return frames.get(name) or frames.get(name + "_original")
    # Bytes each return takes off.
    rets = {}
    for n, f in frames.items():
        own, tails = set(), set()
        for _, toks, _, _ in f.ops:
            for i, t in enumerate(toks):
                if t[0] == "ret":
                    last = toks[i - 1] if i else None
                    if last and last[0] == "inc" and last[1] == "esp":
                        own.add(last[2])
                    elif last and last[0] == "call":
                        tails.add(last[1])
                    else:
                        own.add(None)
        rets[n] = (own, tails)
        f.tails = tails

    def pops(name, seen=()):
        f = find(name)
        if f is None or f.name in seen:
            return set() if f else {None}
        own, tails = rets[f.name]
        found = set(own)
        for t in tails:
            found |= pops(t, (*seen, f.name))
        return found
    for n, f in frames.items():
        found = pops(n)
        f.never = not found and name_is_code(f)
        f.pops = found.pop() if len(found) == 1 else None

    def look(name):
        f = find(name)
        if f is None:
            return (True, taken_off[name], (), True) if name in taken_off else (False, None, SAVED, False)
        return f.keeps, f.pops, f.lost, "never" if f.never else not f.why
    callers = {}
    for n, f in frames.items():
        for c in f.calls:
            g = find(c)
            if g:
                callers.setdefault(g.name, set()).add(n)
    todo = list(frames)
    args = {n: f.sites for n, f in frames.items()}
    found_sites = {}
    for _ in range(40):
        changed = set()
        for n in todo:
            f = frames[n]
            f.sites = args[n]
            before = (f.keeps, f.lost, f.why)
            try:
                f.lost, f.own, found_sites[n], f.why = fit(f, look)
            except Weird as weird:
                f.lost, f.own, f.why, found_sites[n] = frozenset(SAVED), True, str(weird), {}
                f.saves, f.restores = {}, {}
            f.keeps = not f.why and not f.lost
            if (f.keeps, f.lost, f.why) != before:
                changed.add(n)
        todo = sorted({c for n in changed for c in callers.get(n, ())})
        if not todo:
            break
    print("frames fitted", fit.count, flush=True)
    for n, f in frames.items():
        f.sites = found_sites[n]
    # The frame handed down in g_seh_ebp.
    for f in frames.values():
        f.inherits = f.reads_seh or (not f.sets_seh and f.indirect)
    changed = True
    while changed:
        changed = False
        for f in frames.values():
            if not f.inherits and not f.sets_seh and any(not find(c) or find(c).inherits for c in f.calls):
                f.inherits = changed = True
    # A function that jumps to another hands it its return address.
    changed = True
    for f in frames.values():
        if any(t[0] == "itail" for _, toks, _, _ in f.ops for t in toks) or any(c in looking for c in f.calls):
            f.own = True
    while changed:
        changed = False
        for f in frames.values():
            if not f.own and any(t in looking or not frames.get(t) or frames[t].own for t in f.tails):
                f.own = changed = True
    for f in frames.values():
        f.ops = None
        if not f.keeps or f.odd:
            f.saves, f.restores = {}, {}        # where they are is not certain: done as they were
    return frames


RETURN_PUSH = re.compile(r"\bPUSH32\((g_esp|esp), (0x[0-9A-F]+u)\); (?=RECOMP_ABI_CALL\(\s*(?:0x[0-9A-Fa-f]+u?|\w+)\s*,\s*(sub_[0-9A-F]{8}(?:_original)?)\s*\)|(sub_[0-9A-F]{8}(?:_original)?)\(\);)")


def rewrite(body, frame, frames, fast):
    """`fast`: names whose callers may leave out the return address, if the function does not look at it."""
    edits = {}
    for n, start, end in frame.saves:
        edits.setdefault(n, []).append((start, end, "RECOMP_DROP"))
    for n, start, end in frame.restores:
        edits.setdefault(n, []).append((start, end, "RECOMP_GIVEN"))
    lines = body.split("\n")
    for n, spots in edits.items():
        text = lines[n]
        for start, end, macro in sorted(spots, reverse=True):
            text = text[:start] + macro + text[text.index("(", start):end] + text[end:]
        lines[n] = text

    def drop(m):
        name = m.group(3) or m.group(4)
        if name not in fast or frames[name].own:
            return m.group(0)
        return f"RECOMP_DROP_RET({m.group(1)}, {m.group(2)}); "
    return RETURN_PUSH.sub(drop, "\n".join(lines))
