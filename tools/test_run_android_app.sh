#!/bin/sh
# Drives tools/run_android_app.sh on any host with a POSIX shell, against a
# stand-in for adb with a device and a test application that asks for a
# tap, or for the console's finger, put down and moved. The stand-in lists the application's window as Android 15 and 11
# did on CI's emulators: with the focus and no touchable region, then not
# visible, then ready, always with the splash screen's and the input
# sink's lines, which name the activity too. A tap that comes before the
# window is ready is dropped, as Android drops it, and the application
# passes only once it was tapped. A window that is never ready fails the
# run with the runner's line saying so.
# Run by tools/check.sh and CI's checks job, in seconds, so that a slip
# in the runner fails here rather than after an emulator's boot.
#
#   tools/test_run_android_app.sh
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/mwin-android-runner.XXXXXX")
trap 'rm -rf "$work"' EXIT

# adb: FAKE_READY says at which look at the windows the application's
# takes touches (never, for 0), FAKE_API whose lines they are, FAKE_ASK
# what the application asks for.
cat >"$work/adb" <<'EOF'
#!/bin/sh
state=$FAKE_STATE
app=org.test.app/maul.window.Activity
# A window's line: its name, whether it is seen, its touchable region.
window() {
    if [ "$FAKE_API" = 35 ]; then
        seen=$([ "$2" = yes ] && echo 0x0 || echo NOT_VISIBLE)
        echo "  6: name=$1, id=4, inputConfig=$seen, applicationInfo.name=ActivityRecord{db u0 $app t1}, touchableRegion=$3, ownerPid=1"
    else
        seen=$([ "$2" = yes ] && echo true || echo false)
        echo "  6: name='Window{$1}', hasFocus=true, visible=$seen, touchableRegion=$3, inputFeatures=0x0"
    fi
}
case "$*" in
"shell dumpsys input")
    echo look >>"$state/looks"
    looks=$(grep -c '' "$state/looks")
    user=
    [ "$FAKE_API" = 35 ] || user='u0 '
    window "82a0829 ${user}Splash Screen org.test.app" yes '[0,0][1080,2340]'
    window "ebdb2 ${user}ActivityRecordInputSink $app" yes '[-10799,-23399][10800,23400]'
    if [ "$FAKE_READY" != 0 ] && [ "$looks" -ge "$FAKE_READY" ]; then
        touch "$state/ready"
        window "6b5d834 $user$app" yes '[0,0][1080,2340]'
    elif [ $((looks % 2)) = 1 ]; then
        window "6b5d834 $user$app" yes '<empty>'
    else
        window "6b5d834 $user$app" no '[0,0][1080,2340]'
    fi
    echo "Input Dispatcher State at time of last ANR:"
    window "6b5d834 $user$app" yes '[0,0][1080,2340]'
    ;;
"shell input tap 5 6" | "emu event mouse 5 6 0 1")
    if [ -f "$state/ready" ]; then
        echo 0 >"$state/failures"
    else
        # The application's own deadline ends it once a tap was lost.
        echo 1 >"$state/failures"
    fi
    ;;
"shell run-as org.test.app cat files/out")
    if [ "$FAKE_ASK" = tap ]; then
        echo "adb: input tap 5 6"
    else
        echo "emu: event mouse 5 6 0 1"
        echo "emu: event mouse 7 6 0 1"
        echo "emu: event mouse 7 6 0 0"
    fi
    [ ! -f "$state/failures" ] || echo "result: $(cat "$state/failures") failures"
    ;;
"shell run-as org.test.app sh -c"*) echo absent ;;
"shell pidof system_server") echo 553 ;;
"shell settings get"*) echo null ;;
"shell cmd uimode night") echo "Night mode: no" ;;
esac
exit 0
EOF
# The runner bounds the broadcasts' wait with timeout, which not every
# host has.
printf '#!/bin/sh\nshift\nexec "$@"\n' >"$work/timeout"
chmod +x "$work/adb" "$work/timeout"

failures=0
# run <name> <api> <ready look> <status> <a line of the output> [<what is
# asked for>]
run() {
    state=$work/$1
    mkdir "$state"
    status=0
    FAKE_STATE=$state FAKE_API=$2 FAKE_READY=$3 FAKE_ASK=${6:-tap} ADB=$work/adb PATH=$work:$PATH \
        sh "$root/tools/run_android_app.sh" test.apk org.test.app >"$state/said" 2>&1 || status=$?
    if [ "$status" = "$4" ] && grep -q "$5" "$state/said"; then
        echo "ok: $1"
    else
        echo "FAIL: $1: status $status, wanted $4 and '$5':"
        sed 's/^/    /' "$state/said"
        failures=$((failures + 1))
    fi
}

run ready_at_once 35 1 0 '^running: adb: input tap 5 6'
run ready_later 35 5 0 '^looked 5 times whether the window takes touches'
run ready_later_android_11 30 4 0 '^looked 4 times whether the window takes touches'
run never_ready 35 0 1 '^the window took no touches in 10 s'
run finger_ready_later 35 5 0 '^looked 5 times whether the window takes touches' finger
if [ "$(grep -c '' "$work/finger_ready_later/looks")" != 5 ]; then
    echo "FAIL: the finger's moves looked at the windows again"
    failures=$((failures + 1))
fi
exit "$((failures > 0))"
