#!/bin/sh
# Build and run the C game's laptop tests (game_test.c). "preview <dir>" draws
# console frames as images instead (render_preview.c). "trace" prints a seeded
# auto-rally event trace: save one before changing the game and diff after, to
# see exactly what changed (it matched the original TypeScript sim exactly):
#   firmware/test/run.sh trace > before.txt
# ################## BEGIN AI-GENERATED CODE ##################
set -e
here=$(cd "$(dirname "$0")" && pwd)
game="$here/../game"
out="${TMPDIR:-/tmp}/pico_tennis_game_test"
if [ "$1" = "preview" ]; then
    # Console frames as images, drawn by the real render.c and VGA driver
    console="$here/../console"
    dir="${2:-.}"
    mkdir -p "$dir"
    cc -std=gnu11 -O2 -w -I"$here/host_vga" -I"$console" -I"$console/VGA" -I"$game" -I"$here/../common" \
       "$here/render_preview.c" "$console/render.c" "$console/VGA/vga16_graphics_v3.c" \
       "$game/physics.c" "$game/movement.c" "$game/sim.c" "$game/pose.c" -lm -o "$out-preview"
    "$out-preview" "$dir"
    exit 0
fi
cc -std=c11 -O2 -Wall -Wextra -Wno-unused-parameter -D_DEFAULT_SOURCE -I"$game" \
   "$here/game_test.c" "$game/physics.c" "$game/movement.c" "$game/sim.c" "$game/pose.c" \
   -lm -o "$out"
"$out" "$@"
[ "$1" = "trace" ] && exit 0
# The remote's orientation filter, and the console's racket tracking
common="$here/../common"
cc -std=c11 -O2 -Wall -Wextra -D_DEFAULT_SOURCE -I"$here/../remote" -I"$common" \
   "$here/imu_filter_test.c" "$here/../remote/imu_filter.c" -lm -o "$out-imu"
"$out-imu"
cc -std=c11 -O2 -Wall -Wextra -D_DEFAULT_SOURCE -I"$here/../console" -I"$common" \
   "$here/racket_track_test.c" "$here/../console/racket_track.c" -lm -o "$out-racket"
"$out-racket"
# ################### END AI-GENERATED CODE ###################
