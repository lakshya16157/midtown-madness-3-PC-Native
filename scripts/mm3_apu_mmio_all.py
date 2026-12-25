"""Route the sound library's accesses to fixed sound-chip registers through mm3_apu_mmio_read32/write32.

Each was a plain memory access that the processor traps: a signal and a decoder for every one. The replaced lines are
whole statements of two shapes, so nothing around them changes; any other shape stops the build.

    mm3_apu_mmio_all.py FILE EXPECTED_STATEMENTS
"""
import re
import sys

path, expected = sys.argv[1], int(sys.argv[2])
with open(path, newline='', encoding='utf-8', errors='surrogateescape') as f:
    text = f.read()
CONST = r'MEM(8|16|32|F|D)\((-?\d+|0x[0-9A-Fa-f]+u?)\)'
INDEX = r'MEM32\((e[a-ds][xpi]) \+ -25165824\)'


def register(token):
    value = int(token.rstrip('u'), 0) & 0xFFFFFFFF
    return value if 0xFE800000 <= value < 0xFE880000 else None


done = 0
out = []
for line in text.split('\n'):
    hits = [m for m in re.finditer(CONST, line) if register(m.group(2)) is not None]
    hits += re.finditer(INDEX, line)
    if hits:
        body = line.rstrip('\r')
        end = line[len(body):]
        hit = hits[0]
        address = ('0x%08Xu' % register(hit.group(2)) if hit.re.pattern == CONST else hit.group(1) + ' + 0xFE800000u')
        place = re.escape(hit.group(0))
        write = re.match(r'^(\s*)' + place + r' = ([^;]+);\s*$', body)
        read = re.match(r'^(\s*)(e[a-ds][xpi]) = ' + place + r';\s*$', body)
        if len(hits) != 1 or not hit.group(0).startswith('MEM32') or not (write or read):
            sys.exit('sound registers: unknown statement: ' + body.strip())
        if write:
            line = '%smm3_apu_mmio_write32(%s, %s);%s' % (write.group(1), address, write.group(2), end)
        else:
            line = '%s%s = mm3_apu_mmio_read32(%s);%s' % (read.group(1), read.group(2), address, end)
        done += 1
    out.append(line)
if done != expected:
    sys.exit('sound registers: expected %d statements, found %d' % (expected, done))
text = '\n'.join(out)
if '#include "mm3_apu_mmio.h"' not in text:
    text = '#include "mm3_apu_mmio.h"\n' + text
with open(path, 'w', newline='', encoding='utf-8', errors='surrogateescape') as f:
    f.write(text)
