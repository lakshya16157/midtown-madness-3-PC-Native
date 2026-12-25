"""Play profile for clang builds, made from the PC version's MSVC PGO database.

The PC PGO build counts every branch while somebody plays. Those counts belong to
another compiler and other source copies, so they are stored here by things that do
not change: guest functions by the address labels of the generated code, engine
functions by their own source lines.

  extract: pgomgr /summary /detail x.pgd > dump.txt, then
           mm3_play_profile.py extract dump.txt counts.json.gz --gen <compiled generated copies of that build>
                               --src <engine sources of that build> ...
  apply:   mm3_play_profile.py apply counts.json.gz out.prof --gen <generated copies to compile> --src <sources> ...
           The result is a clang sample profile (-fprofile-sample-use).
"""
import argparse
import collections
import difflib
import glob
import gzip
import json
import os
import re

GUEST = re.compile(r'(sub_[0-9A-F]{8}(?:_original|_gen|_generated)?)$')
GEN_DEF = re.compile(r'(?:[A-Za-z_][\w ]* \**)?\b((?:sub|fs)_[0-9A-F]{8}\w*)\((?:void|RECOMP_FAST_PARAMS)\)\s*(\{)?$')
C_DEF = re.compile(r'^(?:[A-Za-z_](?:[\w \*]|\(\w+\))*?[ \*])(\w+)\s*\(')
LABEL = re.compile(r'\s*loc_([0-9A-F]{8}):')


def read(path):
    with open(path, encoding='utf-8', errors='replace', newline=None) as f:
        return f.read().split('\n')


def generated(folder):
    """name -> (lines, line of the name, line of '{', line of '}'), all 0-based."""
    out = {}
    for path in sorted(glob.glob(os.path.join(folder, '*.c'))):
        lines = read(path)
        i = 0
        while i < len(lines):
            m = GEN_DEF.match(lines[i])
            if m:
                j = i if m[2] else i + 1
                if lines[j].rstrip().endswith('{'):
                    e = j
                    while lines[e] != '}':
                        e += 1
                    out.setdefault(m[1], (lines, i, j, e))
                    i = e
            i += 1
    return out


def engine(folders, skip=None):
    """The same for hand-written C, a list per name: #if variants and statics share names."""
    out = {}
    for folder in folders:
        for path in sorted(glob.glob(os.path.join(folder, '**', '*.[ch]'), recursive=True)):
            if re.search(r'[\\/](gen|d3d8_gl)[\\/]', path) or skip and re.search(skip, path):
                continue
            lines = read(path)
            i = 0
            while i < len(lines):
                m = C_DEF.match(lines[i])
                j = i
                if m and not lines[i].rstrip().endswith(';'):
                    while j < min(i + 10, len(lines)) and '{' not in lines[j] and ';' not in lines[j]:
                        j += 1
                    if j < len(lines) and '{' in lines[j]:
                        e = j
                        if lines[j].rstrip().endswith('}'):
                            pass
                        else:
                            while e < len(lines) and not lines[e].startswith('}'):
                                e += 1
                        out.setdefault(m[1], []).append((lines, i, j, e))
                        i = e
                i += 1
    return out


def dump(path):
    """name -> list of (entry count, dynamic instructions, [(first line, last line, count, branch?)])"""
    out, cur = {}, None
    for l in open(path, encoding='utf-8-sig', errors='replace'):
        m = re.match(r'(\S+)\s+(\d+)\s+(\d+)\s+(\d+)\s+[\d.]+\s+[\d.]+\s*$', l)
        if m:
            cur = [int(m[2]), int(m[4]), []]
            out.setdefault(m[1], []).append(cur)
            continue
        m = re.match(r'\s+Blk\s*\d+:\s*(\d+)-\s*(\d+)\s+(\d+) \(\s*[\d.]+%\)s\s+(\d+) \(', l)
        if m and cur is not None:
            a, b, static, dynamic = map(int, m.groups())
            n = dynamic // max(static, 1)
            if n < 1 << 44:     # a few counters are garbage
                cur[2].append([a, b, n, False])
        elif cur and cur[2] and l.lstrip().startswith('taken ('):
            cur[2][-1][3] = True
        elif l.startswith('c:\\'):
            cur = None
    return out


def count_at(blocks, line):
    c = [b[2] for b in blocks if b[0] <= line <= b[1]]
    return max(c) if c else None


def place(blocks, src):
    """The shift from the dump's line numbers to 0-based lines of the file, by its branches."""
    lines, _, s, e = src
    first = blocks[0][0]
    best = None
    for shift in range(s - first - 3, s - first + 8):
        ok = n = 0
        for a, b, _, br in blocks:
            if br and s <= b + shift <= e:
                n += 1
                ok += bool(re.search(r'\bif\b|\?|\bfor\b|\bwhile\b|\bswitch\b|ICALL|CALL|MEM|TEST|&&|\|\|', lines[b + shift]))
                ok += ('goto' in lines[b + shift])
        over = max((b[1] for b in blocks if b[1] + shift <= e + 6), default=0) + shift - e
        score = (ok / n if n else 0) - abs(over) * .05
        if best is None or score > best[0]:
            best = (score, shift)
    return best


def sections(src):
    """[(label, [lines])] of a generated function."""
    lines, _, s, e = src
    out = []
    for i in range(s + 1, e):
        m = LABEL.match(lines[i])
        if m:
            out.append((m[1], [i]))
        elif out and lines[i].strip() not in ('', '}'):
            out[-1][1].append(i)
    return out


def extract(a):
    d = dump(a.dump)
    gen, eng = generated(a.gen[0]), engine(a.src, a.skip)
    guest, host = {}, {}
    st = collections.Counter()
    for name, funcs in d.items():
        g = GUEST.match(name)
        f = max(funcs, key=lambda x: x[1])
        kind = 'guest' if g else 'host'
        st[kind + ' all'] += f[1]
        if not g and len(funcs) > 1:
            st['host, same name twice'] += f[1]
            continue
        src = gen.get(name) if g else None
        if src and f[2]:
            score, shift = place(f[2], src)
            secs = sections(src)
            res = {}
            for label, ls in secs:
                c = None
                for i in ls[1:3] or ls:
                    c = count_at(f[2], i - shift)
                    if c is not None:
                        break
                if c is not None:
                    res[label] = c
            guest[name] = [f[0], res]
            st['guest mapped'] += f[1]
            st['labels'] += len(secs)
            st['labels with a count'] += len(res)
        elif not src and name in eng and f[2]:
            line = f[2][0][0] - 1
            lines, i0, s, e = min(eng[name], key=lambda v: abs(v[2] - line))
            inside = [b for b in f[2] if i0 <= b[0] - 1 and b[1] - 1 <= e]
            if not (i0 <= f[2][0][0] - 1 <= s + 2) and not inside:
                st['host, lines elsewhere'] += f[1]
                continue
            cs = [count_at(inside, i + 1) for i in range(i0, e + 1)]
            if not f[0]:
                host[name] = [0, [], []]
            else:
                host[name] = [f[0], [x.strip() for x in lines[i0:e + 1]], cs]
            st['host mapped'] += f[1]
        elif not f[2] and g:
            guest[name] = [f[0], {}]
        else:
            st[kind + ' not found'] += f[1]
            a.verbose and f[1] > 2e9 and print('  not found', name, f[1])
    with gzip.open(a.out, 'wt', encoding='utf-8') as o:
        json.dump({'guest': guest, 'host': host}, o, separators=(',', ':'))
    print(len(guest), 'guest functions,', len(host), 'engine functions')
    for k, v in sorted(st.items()):
        print('  %-26s %d' % (k, v))


def apply(a):
    with gzip.open(a.dump, 'rt', encoding='utf-8') as f:
        data = json.load(f)
    gen = {}
    for folder in a.gen:
        gen.update(generated(folder))
    eng = engine(a.src, a.skip)
    out, st = [], collections.Counter()

    def write(name, head, body):
        # clang's flow solver (-sample-profile-use-profi) needs minutes for counts in the
        # billions; only the proportions matter. What ran at all stays above zero.
        head = (head >> 10) + (head > 0)
        body = {k: (v >> 10) + (v > 0) for k, v in body.items() if 0 <= k < 65536}
        # A total of 0 would mean "not in the profile"; 1 with empty lines means "never runs".
        out.append((sum(body.values()), '%s:%d:%d\n' % (name, max(1, sum(body.values())), head) +
                    ''.join(' %d: %d\n' % kv for kv in sorted(body.items()))))

    for name, (head, labels) in data['guest'].items():
        src = gen.get('fs_' + name[4:]) or gen.get(name)
        cname = 'fs_' + name[4:] if 'fs_' + name[4:] in gen else name
        if not src:
            st['guest gone'] += 1
            continue
        body = {}
        for label, ls in sections(src):
            c = labels.get(label) if head else 0
            if c is None:
                continue
            for i in ls[1:] or ls:
                body[i - src[1]] = c
        write(cname, head, body)
        st['guest'] += 1
    for name, (head, old, counts) in data['host'].items():
        if name not in eng:
            st['engine gone'] += 1
            continue
        lines, i0, s, e = eng[name][0] if len(eng[name]) == 1 else max(eng[name], key=lambda v:
            len(set(old) & {x.strip() for x in v[0][v[1]:v[3] + 1]}))
        body = {}
        if not head:
            body = {i - i0: 0 for i in range(s + 1, e)}
        else:
            new = [x.strip() for x in lines[i0:e + 1]]
            for x, y, n in difflib.SequenceMatcher(None, old, new, autojunk=False).get_matching_blocks():
                for k in range(n):
                    if counts[x + k] is not None:
                        body[y + k] = counts[x + k]
        write(name, head, body)
        st['engine'] += 1
    out.sort(key=lambda x: -x[0])
    with open(a.out, 'w', encoding='utf-8', newline='\n') as f:
        f.writelines(x[1] for x in out)
    # The linker puts the hottest functions together by itself (.text.hot); this is the
    # order for the others that ran, which it would leave among code nobody uses.
    counts = sorted((int(l.split(': ')[1]) for x in out for l in x[1].split('\n')[1:] if l), reverse=True)
    total, run, hot = sum(counts), 0, 0
    for hot in counts:
        run += hot
        if run >= .99 * total:
            break
    with open(a.out + '.order', 'w', encoding='utf-8', newline='\n') as f:
        for x in out:
            if x[0] and max(int(l.split(': ')[1]) for l in x[1].split('\n')[1:] if l) < hot:
                f.write(x[1].split(':')[0] + '\n')
    print(dict(st))


p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument('mode', choices=['extract', 'apply'])
p.add_argument('dump')
p.add_argument('out')
p.add_argument('--gen', nargs='+', default=[])
p.add_argument('--src', nargs='+', default=[])
p.add_argument('--skip', help='source files this build does not compile (regular expression)')
p.add_argument('--verbose', action='store_true')
a = p.parse_args()
globals()[a.mode](a)
