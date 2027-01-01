#!/usr/bin/env bash
# Runs X11 tests under each window manager, all at once, each on an Xvfb of
# its own: the arguments "running all" have a test take the window manager
# that runs on DISPLAY for its own, and check everything it can.
#
#   [MANAGERS="openbox mutter"] tools/run_x11_managers.sh <test program>...
#
# A window manager that does not start fails the run: the tests wait for it
# to take a window first.
set -euo pipefail

read -ra managers <<<"${MANAGERS:-openbox xfwm4 metacity icewm}"
work=$(mktemp -d)

# The display number an Xvfb chose, once it takes connections.
display() {
    local file=$1
    for _ in $(seq 1 100); do
        if [ -s "$file" ]; then
            cat "$file"
            return 0
        fi
        sleep 0.1
    done
    return 1
}

# Every test under one window manager, in a subshell that ends what it
# started.
under() {
    local manager=$1
    shift
    local pids=() failed=0
    trap 'kill "${pids[@]}" 2>/dev/null || true' EXIT
    export HOME="$work/$manager" XDG_RUNTIME_DIR="$work/$manager/run"
    mkdir -p "$XDG_RUNTIME_DIR"
    chmod 700 "$XDG_RUNTIME_DIR"
    unset WAYLAND_DISPLAY
    Xvfb -displayfd 3 -screen 0 1280x800x24 -nolisten tcp 3>"$HOME/display" >/dev/null 2>&1 &
    pids+=($!)
    DISPLAY=":$(display "$HOME/display")"
    export DISPLAY
    local command=("$manager")
    [ "$manager" != mutter ] || command=(mutter --x11)
    dbus-run-session -- "${command[@]}" >"$HOME/log" 2>&1 &
    pids+=($!)
    for test in "$@"; do
        echo "== $(basename "$test") under $manager"
        if ! timeout 900 "$test" running all; then
            echo "::error::$(basename "$test") failed under $manager"
            failed=1
        fi
    done
    [ "$failed" = 0 ] || tail -20 "$HOME/log"
    exit "$failed"
}

jobs=()
for manager in "${managers[@]}"; do
    mkdir -p "$work/$manager"
    (under "$manager" "$@") >"$work/$manager.txt" 2>&1 &
    jobs+=($!)
done
failed=0
for i in "${!managers[@]}"; do
    wait "${jobs[$i]}" || failed=1
    cat "$work/${managers[$i]}.txt"
done
rm -rf "$work"
exit "$failed"
