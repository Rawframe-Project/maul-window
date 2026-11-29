#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Sirac Ozmen
#
# Builds Maul Window and its rivals, SDL3 and GLFW
# (tools/compare/CMakeLists.txt), and runs each harness's cases
# (tools/compare/bench.h) on a private Xvfb and headless weston of the
# display fixture (tools/test_display.sh) and a private session bus, as
# a desktop has one, with nothing to start on demand; it stops them at
# the end. No harness reaches the user's own display or buses. Linux
# only. Run it on an idle machine; timings are never a CI gate.
#
#     tools/compare/run.sh [case-pattern]
#
# The pad case needs a writable /dev/uinput and readable
# /dev/input/event*; without them it is reported as failed and the run
# goes on. COMPARE_WRAP runs each harness under a command, such as
# "valgrind --tool=callgrind" to see where a case's time goes; its
# timings then compare nothing. Writes out/compare/results.txt.

set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
out=$root/out/compare
pattern=${1:-.}
mkdir -p "$out"

CC=${CC:-clang-20} cmake -S "$root/tools/compare" -B "$out/build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$out/build" --target compare_maul compare_sdl3 compare_glfw >/dev/null

# The fixture's servers, private to this run: a display number from the
# PID, so that two runs on one machine do not meet.
runtime=$out/runtime
display=$((200 + $$ % 300))
mkdir -p "$runtime"
chmod 700 "$runtime"
bus=
Stop() {
    if [ -n "$bus" ]; then
        kill "$bus" 2>/dev/null || true
        wait "$bus" 2>/dev/null || true
    fi
    "$root/tools/test_display.sh" stop "$runtime"
}
trap Stop EXIT
"$root/tools/test_display.sh" start "$runtime" "$display" wayland

# The session bus: a dbus-daemon of this run's own, which writes its
# address once it listens. The system bus is left unreachable.
cat >"$runtime/bus.conf" <<CONF
<busconfig><type>session</type><listen>unix:path=$runtime/bus</listen>
<policy context="default"><allow send_destination="*"/><allow receive_sender="*"/>
<allow own="*"/></policy></busconfig>
CONF
rm -f "$runtime/bus.address"
dbus-daemon --config-file="$runtime/bus.conf" --nofork --nopidfile --print-address=1 \
    >"$runtime/bus.address" 2>/dev/null &
bus=$!
for _ in $(seq 50); do
    [ -s "$runtime/bus.address" ] && break
    sleep 0.1
done
[ -s "$runtime/bus.address" ] || { echo "run.sh: the session bus did not start" >&2; exit 1; }
export DBUS_SESSION_BUS_ADDRESS=unix:path=$runtime/bus
export DBUS_SYSTEM_BUS_ADDRESS=unix:path=$runtime/no-bus

results=$out/results.txt
: >"$results"

# Runs one harness's case on one window system; a case that fails is
# reported, and the run goes on.
RunCase() {
    local system=$1 library=$2 case=$3
    local line
    if [ "$system" = wayland ]; then
        line=$(env -u DISPLAY XDG_RUNTIME_DIR="$runtime" WAYLAND_DISPLAY=wayland-mwin \
            SDL_VIDEO_DRIVER=wayland COMPARE_PLATFORM=wayland \
            ${COMPARE_WRAP:-} "$out/build/compare_$library" "$case" 2>&1 | tail -1) || true
    else
        line=$(env -u WAYLAND_DISPLAY DISPLAY=":$display" SDL_VIDEO_DRIVER=x11 \
            COMPARE_PLATFORM=x11 ${COMPARE_WRAP:-} "$out/build/compare_$library" "$case" 2>&1 |
            tail -1) || true
    fi
    printf '%-8s %s\n' "$system" "${line:-$case $library failed: no output}" | tee -a "$results"
}

for case in frame create keys mouse pad lookup; do
    if ! [[ $case =~ $pattern ]]; then
        continue
    fi
    for library in maul sdl3 glfw; do
        case $case in
        frame | create)
            RunCase x11 "$library" "$case"
            RunCase wayland "$library" "$case"
            ;;
        lookup)
            RunCase none "$library" "$case"
            ;;
        *)
            # Input is injected through the X server and the kernel.
            RunCase x11 "$library" "$case"
            ;;
        esac
    done
done
