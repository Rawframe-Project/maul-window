#!/bin/sh
# Runs a test application in the iOS simulator: installs the
# bundle on the booted device (or MWIN_IOS_DEVICE), launches it with its
# output in a file, and waits, three minutes at most, for the closing
# line its quit prints, "result: N failures". simctl launch returns once
# the application runs, not when it ends, and the library never ends the
# process, so the runner ends it. A line "simctl: <verb> <arguments>"
# the test writes is run once, as "xcrun simctl <verb> <device>
# <arguments>", so that the test drives what only the system can do
# (another application in front of it, and its own brought back). A line
# "idb: <arguments>" is run once as "idb <arguments> --udid <device>", for
# what only idb can do: a touch through the simulator's own input. Each
# is timed, and once it returns the runner writes how many of the test's
# lines it has run to the file MWIN_TEST_RAN names, so that the test can
# tell a command still running from one done. Passes
# when the line says 0 failures; otherwise shows the application's
# errors, and where it is stuck or why it ended. A launch simctl refuses,
# or answers without a process, fails the run at once with simctl's
# words, after one more install and launch when FrontBoard did not know
# the application. While the simulator says it is still installing the
# application, the runner waits, a minute at most, and launches then.
#
# Bringing the application back is the simulator's to do, and on a cold
# runner it sometimes leaves the application in the background although
# the launch returned. The test writes "active at T s" each time UIKit
# makes it active, so the runner sends the launch back again when none
# came 20 s after the last returned, twice at most, and fails the run if
# the application is still in the background 20 s after the second.
set -eu
app=$1
device=${MWIN_IOS_DEVICE:-booted}

# The device's UDID, which idb needs where simctl takes "booted".
udid() {
    if [ "$device" = booted ]; then
        xcrun simctl list devices booted | sed -n 's/.*(\([0-9A-F-]\{36\}\)) (Booted).*/\1/p' | head -1
    else
        echo "$device"
    fi
}
name=$(basename "$app" .app)
id=$(/usr/libexec/PlistBuddy -c 'Print CFBundleIdentifier' "$app/Info.plist")
out=$(mktemp "${TMPDIR:-/tmp}/mwin-ios-out.XXXXXX")
err=$(mktemp "${TMPDIR:-/tmp}/mwin-ios-err.XXXXXX")
said=$(mktemp "${TMPDIR:-/tmp}/mwin-ios-launch.XXXXXX")
ranfile=$(mktemp "${TMPDIR:-/tmp}/mwin-ios-ran.XXXXXX")
start=$(date +%s)
install_app() {
    xcrun simctl install "$device" "$app"
    echo "installed $id in $(($(date +%s) - start)) s"
}
# Launches the application: pid is its process, empty when simctl
# failed or named none, and said holds what simctl wrote.
# simctl says "<id>: <pid>"; the simulator's processes are the host's.
# The application writes its output where MWIN_TEST_OUT names, simctl's
# own redirection giving nothing on a CI runner.
launch() {
    pid=
    if SIMCTL_CHILD_MWIN_TEST_OUT="$out" SIMCTL_CHILD_MWIN_TEST_RAN="$ranfile" \
        xcrun simctl launch --terminate-running-process --stderr="$err" "$device" "$id" \
        >"$said" 2>&1; then
        pid=$(sed -n 's/^.*: \([0-9][0-9]*\)$/\1/p' "$said" | tail -1)
    fi
}
# An install that returned may still be going on in the simulator, which
# refuses the launch until it is done.
launch_installed() {
    installed=$(date +%s)
    launch
    while [ -z "$pid" ] && grep -q 'is installing or uninstalling' "$said" &&
        [ $(($(date +%s) - installed)) -lt 60 ]; do
        echo "still installing at $(($(date +%s) - start)) s"
        sleep 2
        launch
    done
}
install_app
launch_installed
# On a cold runner the simulator sometimes installs the application
# without FrontBoard knowing it, and refuses its launch before any of
# the test runs: installing it again and launching once more is a retry
# of the simulator, not of the test.
if [ -z "$pid" ] && grep -q 'is unknown to FrontBoard' "$said"; then
    cat "$said"
    echo "the launch was refused, the application unknown to FrontBoard: installing it again"
    install_app
    launch_installed
fi
if [ -z "$pid" ]; then
    cat "$said"
    echo "the launch failed after $(($(date +%s) - start)) s, before the test ran"
    rm -f "$out" "$err" "$said" "$ranfile"
    exit 1
fi
echo "launched as $pid in $(($(date +%s) - start)) s"
launched=$(date +%s)
ran=0
# The runs that bring the application back still waiting for it to be
# active: when the last returned, how many came, and the active lines
# written before it.
back=
again=0
actives=0
limit=180
ended=
while ! grep -q '^result: ' "$out"; do
    now=$(date +%s)
    if [ $((now - launched)) -ge "$limit" ]; then
        ended="ended by the runner's $limit s limit, before the test's closing line"
        break
    fi
    if [ -n "$back" ]; then
        if [ "$(grep -c '^active at ' "$out" || true)" -gt "$actives" ]; then
            back=
        elif [ $((now - back)) -ge 20 ]; then
            if [ "$again" -eq 2 ]; then
                ended="still in the background 20 s after the launch back was sent again twice"
                break
            fi
            again=$((again + 1))
            echo "launch back sent again at $((now - start)) s, none active 20 s after the last"
            xcrun simctl launch "$device" "$id" >/dev/null || echo "simctl launch failed"
            back=$(date +%s)
        fi
    fi
    commands=$(grep -e '^simctl: ' -e '^idb: ' "$out" || true)
    count=$(printf '%s' "$commands" | grep -c '' || true)
    while [ "$ran" -lt "$count" ]; do
        ran=$((ran + 1))
        line=$(printf '%s\n' "$commands" | sed -n "${ran}p")
        echo "running: $line"
        began=$(date +%s)
        if [ "${line#idb: }" != "$line" ]; then
            # shellcheck disable=SC2086 # its arguments, as written
            idb ${line#idb: } --udid "$(udid)" >/dev/null || echo "idb failed"
            echo "  took $(($(date +%s) - began)) s, done at $(($(date +%s) - launched)) s"
            echo "$ran" >"$ranfile.part" && mv "$ranfile.part" "$ranfile"
            continue
        fi
        # shellcheck disable=SC2086 # the verb and its arguments, as written
        set -- ${line#simctl: }
        verb=$1
        shift
        if [ "$verb $*" = "launch $id" ]; then
            actives=$(grep -c '^active at ' "$out" || true)
        fi
        xcrun simctl "$verb" "$device" "$@" >/dev/null || echo "simctl $verb failed"
        if [ "$verb $*" = "launch $id" ]; then
            back=$(date +%s)
        fi
        echo "  took $(($(date +%s) - began)) s, done at $(($(date +%s) - launched)) s"
        echo "$ran" >"$ranfile.part" && mv "$ranfile.part" "$ranfile"
    done
    sleep 0.2
done
echo "waited until $(($(date +%s) - start)) s, the launch back sent again: $again"
[ -n "$ended" ] && echo "$ended"
cat "$out"
status=1
if grep -qx 'result: 0 failures' "$out"; then
    status=0
else
    cat "$err"
    # Where a stuck application is, or why it ended.
    if kill -0 "$pid" 2>/dev/null; then
        stacks=$(mktemp "${TMPDIR:-/tmp}/mwin-ios-stacks.XXXXXX")
        sample "$pid" 1 -file "$stacks" >/dev/null 2>&1 &
        sleep 15
        grep -v '^ *$' "$stacks" | head -100 || true
        rm -f "$stacks"
    else
        report=$(ls -t "$HOME"/Library/Logs/DiagnosticReports/"$name"* 2>/dev/null | head -1)
        [ -n "$report" ] && head -c 6000 "$report"
    fi
fi
xcrun simctl terminate "$device" "$id" >/dev/null 2>&1 || true
rm -f "$out" "$err" "$said" "$ranfile"
exit $status
