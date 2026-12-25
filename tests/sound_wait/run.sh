#!/bin/bash
# run.sh <Linux build directory> <first core> [NAME=value ...]
# Builds the harness from that build's objects (clang, MM3_THIN_LTO=OFF, MM3_GEN_FAST=OFF) and runs it once. No window,
# no sound. The working directory needs the game's files as the game does (game_files/default.xbe).
H=$(cd "$(dirname "$0")" && pwd); B=$(cd "$1" && pwd); C=$2; shift 2
W=$B/sound_wait; mkdir -p "$W"
if [ ! -x "$W/harness" ] || [ -n "$(find "$H/harness.c" "$B/mm3_recomp" -newer "$W/harness")" ]; then
    CC=$(ninja -C "$B" -t commands mm3_recomp | grep "src/main.c.o" | head -1 | sed -E 's# -MD -MT .*##')
    LD=$(ninja -C "$B" -t commands mm3_recomp | tail -1 | sed -E "s#^: && ##; s# && :\$##; s#CMakeFiles/mm3_recomp.dir/src/main.c.o#$W/harness.o#; s# -o mm3_recomp # -o $W/harness #")
    LD=${LD/-pthread/-pthread -Wl,--wrap=mcpx_apu_dsp_frame -Wl,--wrap=mcpx_apu_vp_frame}
    (cd "$B" && eval "$CC -Wno-everything -D_GNU_SOURCE -o $W/harness.o -c $H/harness.c" && eval "$LD") || exit 1
fi
env -u WAYLAND_DISPLAY -u DISPLAY SDL_VIDEO_DRIVER=dummy XDG_DATA_HOME="$(mktemp -d)" H_CPU="$C" "$@" \
    timeout "${T:-60}" "$W/harness" 2> "$W/last-$C.err"
