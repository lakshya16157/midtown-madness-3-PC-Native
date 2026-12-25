"""The x87 stack depth at every point of the generated functions, worked out for the
whole program (used by scripts/mm3_gen_fast.py).

A compiler knows how deep the x87 stack is at each instruction, so the emulated
one needs no top pointer inside a function: `st(1)` at depth 3 is always the same
local variable. What crosses a call is the few values the callee takes on the
stack (almost none do) and the result a function returning float leaves there.

    analyse(functions) -> {name: Info}

Info.net     entries the function leaves on the stack (0, or 1 for a float result;
             negative when it consumes arguments)
Info.args    how many entries below its own it reads or writes
Info.maybe   net could not be told from the code: a function that ends in a call
             through a pointer hands on whatever that call returned
Info.sites   for every x87 operation and call, the depth there
Info.why     why the function keeps the emulated stack instead, or ""

The effect of a call through a pointer is not known either. It returns nothing or
one value, and what follows shows which: a result is always popped, so taking it
for nothing leaves the stack short by one further on.
"""
import re

TOKEN = re.compile(
    r"(?P<push>\bfp_push\()|(?P<pop>\bfp_pop\(\))|(?P<top>\bfp_top\(\))|(?P<st1>\bfp_st1\(\))|"
    r"\bfp_st\((?P<st>\d+)\)|x87_slot\[\(x87_rel \+ (?P<slot>\d+)\) & 7\]|(?P<slot0>x87_slot\[x87_rel\])|"
    r"(?P<status>\(\(\(x87_base \+ x87_rel\) & 7u\) << 11\))|"
    r"RECOMP_ABI_CALL\(\s*(?:0x[0-9A-Fa-f]+u?|\w+)\s*,\s*(?P<abi>sub_[0-9A-F]{8}(?:_original)?)\s*\)|"
    r"(?<![\w(])(?P<direct>sub_[0-9A-F]{8}(?:_original)?)\(\);|"
    r"(?P<icall>\bRECOMP_I(?:CALL|TAIL)\w*)\(|(?P<host>\b(?:mm3|xbox)_\w+)\(|"
    r"(?P<ret>\breturn;)|\bgoto (?P<goto>loc_[0-9A-F]{8}\w*);")
RAW = re.compile(r"\b(?:x87_rel|x87_slot|x87_base|g_fp_top|g_fp_stack)\b")
LABEL = re.compile(r"(loc_[0-9A-F]{8}\w*): ;")
PURE_HOST = ("xbox_ReadTimeStampCounter", "xbox_Cpuid", "xbox_PortIn", "xbox_PortOut")
CC_WRITE = re.compile(r"\bg_fp_cc = |RECOMP_X87_WITH_CC")
CC_READ = re.compile(r"\bg_fp_cc\b(?! = )")


# The C runtime's math entries (net, arguments): pow and fmod take two values and leave one, floor and
# ceil one for one. Their insides jump about with values on the stack, so they keep the emulated one.
KNOWN = {"sub_00095438": (-1, 2), "sub_0009B884": (-1, 2), "sub_0009B873": (0, 1), "sub_0009B8C2": (0, 1),
         "sub_00095338": (0, 1), "sub_00095355": (0, 1), "sub_0009B628": (0, 1), "sub_0009B5BF": (0, 1),
         "sub_000BBCDC": (0, 1), "sub_000BBCF9": (0, 1)}
MATH = ((0x95279, 0x95620), (0x9B300, 0x9BD60), (0xBBCDC, 0xBBE00))


class Info:
    __slots__ = ("name", "lines", "net", "args", "maybe", "sites", "why", "uses", "deepest", "guesses", "loose", "cc", "short", "host", "resolved",
                 "blocks", "inside")

    def __init__(self, name):
        self.name, self.net, self.args, self.maybe, self.sites = name, 0, 0, False, {}
        self.why, self.uses, self.deepest, self.guesses, self.loose, self.cc = "", False, 0, {}, [], False
        self.host, self.resolved = False, None


def close(text, at):
    """The index after the parenthesis that closes the one at `at`."""
    depth = 0
    for i in range(at, len(text)):
        depth += (text[i] == "(") - (text[i] == ")")
        if not depth:
            return i + 1
    raise ValueError("unbalanced")


def tokens(line):
    """(position, kind, value) in the order they take effect: a push after its argument."""
    out = []
    for m in TOKEN.finditer(line):
        kind = m.lastgroup
        if kind == "push":
            i = close(line, m.end() - 1) - 1
            out.append((i, "push", m.start(), m.start(), i + 1))
        elif kind in ("st", "slot"):
            out.append((m.start(), "st", int(m.group(kind)), *m.span()))
        elif kind == "st1":
            out.append((m.start(), "st", 1, *m.span()))
        elif kind in ("top", "slot0"):
            out.append((m.start(), "st", 0, *m.span()))
        elif kind in ("abi", "direct"):
            out.append((m.start(), "call", m.group(kind), *m.span()))
        elif kind == "host":
            if m.group(kind) not in PURE_HOST:
                out.append((m.start(), "host", m.group(kind), m.start(), close(line, m.end() - 1)))
        elif kind == "icall":
            out.append((m.start(), kind, m.group(kind), m.start(), close(line, m.end() - 1)))
        else:
            out.append((m.start(), kind, m.group(kind), *m.span()))
    out.sort(key=lambda t: t[0])
    return out


def parse(body):
    """[(label or None, tokens, conditional)] for each line; None for the lines of the macros."""
    lines, in_macro = [], False
    for text in body.split("\n"):
        macro = in_macro or text.lstrip().startswith("#")
        in_macro = macro and text.endswith("\\")
        if macro:
            lines.append((None, (), False, False, False))
            continue
        m = LABEL.match(text)
        code = text.split("/*")[0] if "/*" in text else text
        s = code.strip()
        never = "RECOMP_ITAIL(_jt)" in code
        found = tokens(text)
        if never:
            found = [(at, "never" if kind == "ret" else kind, *rest) for at, kind, *rest in found if kind != "icall"]
        lines.append((m.group(1) if m else None, found, s.startswith(("if", "case", "default", "switch", "{ if")),
                      bool(CC_READ.search(code)), bool(CC_WRITE.search(code))))
    return lines


def blocks(body):
    """({line: "+", "-" or "-+"}, lines inside): where an `if` with a block of several lines (the hooks have
    them) begins, ends, or turns to its else. What jumps away in there ends the block, not the function."""
    found, inside, stack, in_macro = {}, set(), [], False
    for n, text in enumerate(body.split("\n")):
        macro = in_macro or text.lstrip().startswith("#")
        in_macro = macro and text.endswith("\\")
        if macro:
            continue
        code = re.sub(r'/\*.*?(?:\*/|$)|//.*|"(?:[^"\\]|\\.)*"', "", text)
        if text.lstrip().startswith("* ") or text.lstrip().startswith("*/"):
            continue
        if any(stack):
            inside.add(n)
        s, marks, base = code.strip(), "", len(stack)
        opener = bool(re.match(r"(?:\} *)?(?:else\b|if\b)", s))
        for c in code:
            if c == "{":
                stack.append(opener)
            elif c == "}" and stack:
                if stack.pop() and len(stack) < base:
                    marks += "-"
        base = min(base, len(stack)) if not marks else base - 1
        if any(stack[max(base, 0):]) and opener:
            marks += "+"
        if marks:
            found[n] = marks
    return found, inside


class Short(Exception):
    """The stack runs short, or two ways meet at different depths."""
    def __init__(self, guesses, why):
        self.guesses, self.why = guesses, why


def walk(info, callee, guess):
    """One pass with the calls through pointers returning what `guess` says."""
    at, sites, returns, args, deepest, loose = {}, {}, [], 0, 0, []
    state = (0, (), 0)              # depth, unsettled calls on the way here, guesses not consumed yet
    work = True
    rounds = 0
    while work:
        work = False
        rounds += 1
        if rounds > 200:
            break
        returns, loose = [], []
        state = (0, ())
        nested = []
        for n, label, toks, conditional in info.short:
            mark = info.blocks.get(n, "")
            if mark.startswith("-") and nested:
                entry, other = nested.pop()
                if mark == "-+":
                    nested.append((entry, state))
                    state = entry
                elif state is None:
                    state = other
                elif other is not None and other[0] != state[0]:
                    raise Short(min(other, state, key=lambda s: s[0])[1], f"depth {other[0]} and {state[0]} meet after a block")
                if not toks:
                    continue
            if label:
                if state is None:
                    state = at.get(label)
                elif label in at:
                    if at[label][0] != state[0]:
                        low = min(at[label], state, key=lambda s: s[0])
                        raise Short(low[1], f"depth {at[label][0]} and {state[0]} meet at {label}")
                    state = at[label]
                else:
                    at[label] = state
            if mark == "+" and (state is None or not toks):
                nested.append((state, state))
            if state is None or not toks:
                continue
            depth, unsettled = state
            ended = False
            for k, (_, kind, value, _, _) in enumerate(toks):
                if kind == "st":
                    if value >= depth + args:
                        if unsettled and value >= depth:
                            raise Short(unsettled, f"st({value}) at depth {depth}")
                        args = value + 1 - depth
                    elif value >= depth and unsettled:
                        raise Short(unsettled, f"st({value}) at depth {depth}")
                    sites[n, k] = depth
                elif kind == "push":
                    sites[n, k] = depth
                    depth += 1
                    if depth > 8:
                        raise Short((), "deeper than eight")
                elif kind == "pop":
                    if depth <= 0:
                        if unsettled:
                            raise Short(unsettled, "pop of an empty stack")
                        args = max(args, 1 - depth)
                    sites[n, k] = depth
                    depth -= 1
                elif kind in ("call", "icall"):
                    net, takes, maybe = callee(value) if kind == "call" else (0, 0, True)
                    sites[n, k] = depth
                    if maybe:
                        net = guess.get((n, k), 0)
                        if not net:
                            unsettled = unsettled + ((n, k),)
                    if takes > depth:
                        if unsettled:
                            raise Short(unsettled, "arguments missing")
                        args = max(args, takes - depth)
                    depth += net
                elif kind == "goto":
                    state = (depth, unsettled)
                    if value not in at:
                        at[value] = state
                        work = True
                    elif at[value][0] != depth:
                        low = min(at[value], state, key=lambda s: s[0])
                        raise Short(low[1], f"depth {at[value][0]} and {depth} meet at {value}")
                elif kind == "never":
                    sites[n, k] = depth
                    ended = True
                elif kind == "ret":
                    sites[n, k] = depth
                    returns.append((depth, unsettled, n))
                    ended = True
                else:
                    sites[n, k] = depth
                deepest = max(deepest, depth)
            state = (depth, unsettled)
            last = toks[-1][1]
            if (last in ("goto", "ret", "never") or ended) and not conditional:
                state = None
            if mark == "+":
                nested.append((state, state))
    nets = {r[0] for r in returns}
    if len(nets) > 1:
        low = min(returns, key=lambda r: r[0])
        raise Short(low[1], f"returns at depths {sorted(nets)}")
    return sites, (nets.pop() if nets else 0), args, deepest, [r for r in returns if r[1]]


def solve(info, callee):
    guess = {}
    for _ in range(400):
        try:
            sites, net, args, deepest, loose = walk(info, callee, guess)
        except Short as short:
            free = [s for s in short.guesses if not guess.get(s)]
            if not free:
                info.why = short.why
                return
            guess[free[-1]] = 1
            continue
        info.sites, info.net, info.args, info.deepest, info.guesses, info.why = sites, net, args, deepest, guess, ""
        info.loose = loose
        info.maybe = bool(loose) and net == 0
        return
    info.why = "undecided"


def stale_status(info):
    """Whether the function reads condition codes a caller or a callee set."""
    at, state = {}, False
    for _ in range(3):
        state = False
        for n, (label, toks, conditional, reads, writes) in enumerate(info.lines):
            conditional = conditional or n in info.inside
            if label:
                here = at.get(label, state)
                state = here if state is None else (here and state) if label in at else state
                at[label] = state
            if state is None:
                continue
            if writes:
                state = True
            elif reads and not state:
                return True
            for _, kind, value, _, _ in toks:
                if kind in ("call", "icall", "host"):
                    state = False
                elif kind == "goto":
                    at[value] = at.get(value, state) and state
            if toks and toks[-1][1] in ("goto", "ret", "never") and not conditional:
                state = None
    return False


def analyse(functions):
    """functions: {name: body}."""
    known = KNOWN
    infos = {}
    for name, body in functions.items():
        info = Info(name)
        info.lines = parse(body)
        info.blocks, info.inside = blocks(body)
        info.short = [(n, l[0], l[1], l[2]) for n, l in enumerate(info.lines) if l[0] or l[1] or n in info.blocks]
        info.cc = stale_status(info)
        info.uses = any(k in ("push", "pop", "st", "status") for l in info.lines for _, k, *_ in l[1])
        left = TOKEN.sub("", "\n".join(l for l, p in zip(body.split("\n"), info.lines) if p[1] or not l.lstrip().startswith("#")))
        left = "\n".join(l for l in left.split("\n") if "_fp_value" not in l and "x87_rel = (x87_rel + 7)" not in l)
        if "g_fp_top" in body.replace("g_fp_top + 7u", "").replace("g_fp_top = (", "") and "RECOMP_X87_ENTER" not in body and info.uses:
            info.why = "x87 state not in locals"
        if any(lo <= int(name[4:12], 16) < hi for lo, hi in MATH) and info.uses:
            info.why = "math runtime"
        if info.cc:
            info.why = "reads an old status"
        infos[name] = info
    for name, info in infos.items():
        for line in info.lines:
            for _, kind, value, _, _ in line[1]:
                if kind == "host" and info.uses:
                    info.host = True
    broken = {n for n, i in infos.items() if i.why}

    def callee(name):
        if name in known:
            net, args = known[name]
            return net, args, False
        info = infos.get(name) or infos.get(name + "_original")
        if info is None or info.why:
            return 0, 0, True
        return info.net, info.args, info.maybe

    callers = {}
    for n, i in infos.items():
        for line in i.lines:
            for _, kind, value, _, _ in line[1]:
                if kind == "call":
                    callers.setdefault(value, set()).add(n)
                    callers.setdefault(value + "_original", set()).add(n)
    todo = [n for n in infos if n not in broken]
    for _ in range(30):
        changed = set()
        for n in todo:
            i = infos[n]
            before = (i.net, i.args, i.maybe, i.why)
            solve(i, callee)
            if (i.net, i.args, i.maybe, i.why) != before:
                changed.add(n)
        todo = sorted({c for n in changed for c in callers.get(n, ()) if c not in broken})
        if not todo:
            break
    for i in infos.values():
        if not i.why and i.args + i.deepest > 8:
            i.why = "deeper than eight with its arguments"
    # What a function hands on from a call through a pointer: a value if any caller takes one.
    for i in infos.values():
        for (n, k), one in i.guesses.items():
            target = i.lines[n][1][k]
            if one and target[1] == "call":
                info = infos.get(target[2]) or infos.get(target[2] + "_original")
                if info is not None:
                    info.resolved = 1
    return infos


def effect(infos, name):
    """(net, args) as a caller finds them, or None when only the call site tells."""
    if name in KNOWN:
        return KNOWN[name]
    info = infos.get(name) or infos.get(name + "_original")
    if info is None or info.why or info.maybe:
        return None
    return info.net, info.args


def settle(name, body, infos):
    """A function that keeps the emulated stack and has values on it across a call. The entry of one that ends in a
    call through a pointer hands on a value whether there is one or not (Info.resolved), which would put
    everything under it one place off (the speedometer needle): the stack is set to what this call site takes."""
    if name not in infos or infos[name].why or not infos[name].uses or "RECOMP_X87_ENTER" not in body:
        return body, 0
    info = Info(name)
    info.lines = parse(body)
    info.blocks, info.inside = blocks(body)
    info.short = [(n, l[0], l[1], l[2]) for n, l in enumerate(info.lines) if l[0] or l[1] or n in info.blocks]

    def callee(value):
        known = effect(infos, value)
        return (*known, False) if known else (0, 0, True)
    solve(info, callee)
    if info.why:
        raise ValueError(f"{name}: {info.why}")
    out, count = [], 0
    for n, (text, line) in enumerate(zip(body.split("\n"), info.lines)):
        edits = []
        for k, (_, kind, value, start, end) in enumerate(line[1]):
            if kind not in ("call", "icall") or value.startswith("RECOMP_ITAIL"):
                continue
            if (n, k) not in info.sites:
                raise ValueError(f"{name}: a call the walk did not reach: {text.strip()}")
            known = effect(infos, value) if kind == "call" else None
            net = known[0] if known else info.guesses.get((n, k), 0)
            edits.append((start, "{ RECOMP_X87_BEFORE; "))
            edits.append((text.index(";", end - 1) + 1, f" RECOMP_X87_SETTLE({net}); }}"))
            count += 1
        for at, new in reversed(edits):
            text = text[:at] + new + text[at:]
        out.append(text)
    return "\n".join(out), count


def slot(depth, i):
    return f"x87_v{(i - depth) & 7}"


def rewrite(info, body, infos):
    """The function's body with every x87 operation on a named local variable. x87_pass[] is what
    crosses a call: the callee's arguments on the way in, those left and the result on the way out."""
    used, keeps = set(), False
    if info.maybe:
        sites = {s for r in info.loose for s in r[1]}
        first = min(sites)
        keeps = any((n, k) > first and t[1] in ("call", "icall") for n, _, toks, _ in info.short for k, t in enumerate(toks))
    else:
        sites = ()

    def name(depth, i):
        used.add((i - depth) & 7)
        return slot(depth, i)
    out = []
    for n, (text, line) in enumerate(zip(body.split("\n"), info.lines)):
        toks = line[1]
        if text.lstrip().startswith(("#define fp_", "#undef fp_")) or "_fp_value" in text or "x87_rel = (x87_rel + 7)" in text \
                or "RECOMP_X87_ENTER" in text:
            continue
        if not toks:
            out.append(text)
            continue
        edits = []
        for k, (_, kind, value, start, end) in enumerate(toks):
            depth = info.sites.get((n, k), 0)
            if kind == "st":
                edits.append((start, end, name(depth, value)))
            elif kind == "push":
                edits.append((start, start + len("fp_push("), f"({name(depth + 1, 0)} = ("))
                edits.append((end - 1, end, "))"))
            elif kind == "pop":
                edits.append((start, end, "((void)0)"))
            elif kind == "status":
                edits.append((start, end, "RECOMP_X87_STATUS_TOP"))
            elif kind in ("call", "icall"):
                known = effect(infos, value) if kind == "call" else None
                net, args = known if known else (info.guesses.get((n, k), 0), 0)
                before = "".join(f"x87_pass[{i}] = {name(depth, i)}; " for i in range(args))
                after = "".join(f" {name(depth + net, i)} = x87_pass[{i}];" for i in range(args + net))
                if keeps and (n, k) in sites:
                    after += " x87_kept = x87_pass[0];"
                if before or after:
                    stop = text.index(";", end - 1) + 1
                    edits.append((start, start, "{ " + before))
                    edits.append((stop, stop, after + " }"))
            elif kind == "host":
                live = depth + info.args
                if live > 0:
                    return None
            elif kind == "ret":
                give = "".join(f"x87_pass[{i}] = {name(depth, i)}; " for i in range(info.args + info.net))
                if keeps:
                    give = "x87_pass[0] = x87_kept; "
                if give:
                    edits.append((start, end, "{ " + give + "return; }"))
        # Edits at one place keep their order.
        for start, end, new in sorted(edits, key=lambda e: (e[0], e[1]), reverse=True):
            text = text[:start] + new + text[end:]
        out.append(text)
    for i in range(info.args):
        used.add(i)
    head = "".join(f"    double x87_v{i} = {f'x87_pass[{i}]' if i < info.args else '0'};\n" for i in sorted(used))
    if info.uses:
        head += "    int x87_cmp = 0; uint16_t x87_cc = 0; (void)x87_cmp; (void)x87_cc;\n"
    if keeps:
        head += "    double x87_kept = 0;\n"
    text = "\n".join(out)
    if RAW.search(text) or re.search(r"\bfp_(?:push|pop|top|st1?)\(", text):
        return None
    if "x87_pass" in text or "x87_pass" in head:
        head = "    double *const x87_pass = RECOMP_X87_PASS;\n" + head
    return head + text
