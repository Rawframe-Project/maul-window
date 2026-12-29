#!/usr/bin/env bash
# Runs an X11 test under each window manager, on an Xvfb of its own: the
# test's argument "running" has it take the window manager that runs on
# DISPLAY for its own.
#
#   tools/run_x11_managers.sh <test program>
#
# A window manager that does not start fails the run: the test would
# otherwise wait for one in vain, or pass against none.
set -euo pipefail

test=$1
managers=(openbox xfwm4 metacity icewm)
work=$(mktemp -d)
pids=()
trap 'kill "${pids[@]}" 2>/dev/null || true; rm -rf "$work"' EXIT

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

failed=0
for manager in "${managers[@]}"; do
    export HOME="$work/$manager" XDG_RUNTIME_DIR="$work/$manager/run"
    mkdir -p "$XDG_RUNTIME_DIR"
    chmod 700 "$XDG_RUNTIME_DIR"
    unset WAYLAND_DISPLAY
    Xvfb -displayfd 3 -screen 0 1280x800x24 -nolisten tcp 3>"$HOME/display" >/dev/null 2>&1 &
    pids+=($!)
    DISPLAY=":$(display "$HOME/display")"
    export DISPLAY
    dbus-run-session -- "$manager" >"$HOME/log" 2>&1 &
    pids+=($!)
    echo "== $manager"
    if ! timeout 300 "$test" running; then
        echo "::error::x11_hidden_mode failed under $manager"
        tail -20 "$HOME/log"
        failed=1
    fi
done
exit "$failed"
