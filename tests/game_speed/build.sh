#!/bin/bash
# build.sh <finished Linux build directory> <program to write>
# The measuring program (harness.c) with that build's objects, in place of its main.c. LINK_EXTRA: more link options
# (-Wl,--thinlto-cache-dir=DIR makes the next link of the same build a matter of seconds).
H=$(cd "$(dirname "$0")" && pwd); B=$(cd "$1" && pwd); OUT=$2
CC=$(ninja -C "$B" -t commands mm3_recomp | grep "src/main.c.o" | grep -v "^: &&" | head -1 | sed -E 's# -MD -MT .*##')
LD=$(ninja -C "$B" -t commands mm3_recomp | tail -1 | sed -E "s#^: && ##; s# && :\$##; s#CMakeFiles/mm3_recomp.dir/src/main.c.o#$OUT.o#; s# -o mm3_recomp # -o $OUT #")
cd "$B" && eval "$CC -Wno-everything -DRECOMP_GENERATED_CODE_USER -I$B/../src/recomp/gen -o $OUT.o -c $H/harness.c" && eval "$LD ${LINK_EXTRA:-}"
