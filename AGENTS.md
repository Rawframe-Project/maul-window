# Maul Window

A C library that gives games, engines and editors their windows, input, gamepads and platform services on Windows, macOS, iOS, Android, Wayland, X11 and the web, and the native handles a GPU layer needs. [overview.md](docs/internals/overview.md) explains how the parts fit, and [maul-conventions.md](docs/internals/maul-conventions.md) has the Maul family's rules. Tests, documentation and pull requests follow the [repository standard](https://github.com/Rawframe-Project/.github/blob/main/docs/repository-standard.md).

It never compromises on:

1. **One contract on every platform.** Every change is a request answered by exactly one completion, everything arrives in one ordered event stream, and the library starts no thread. What a platform cannot do answers unsupported; it never differs in silence.
2. **Nothing lost silently.** Discrete input is never merged or dropped without a reset in its place; no notification is dropped; no payload answers the wrong request.
3. **Fixed memory,** allocated at context creation within `mwinLimits`.
4. **Hostile input.** What a platform, a device or another program hands over is validated or repaired first, in every build.
5. **No graphics.** Native handles only; no graphics API header.

## Commands

```sh
tools/check.sh quick            # what the pre-push hook runs; builds nothing
tools/check.sh changed          # adds clang-tidy and the tests the changes reach
tools/check.sh pr               # what the pull request check runs on Linux; full goes further
cmake --preset linux-clang-20-asan && cmake --build --preset linux-clang-20-asan
ctest --preset linux-clang-20-asan -L clipboard               # one suite, by label
ctest --test-dir out/linux-clang-20-asan -LE integration      # what needs no window system
```

CI is the full check: before a push, run the tests the change reaches, not a whole tier. [test-environments.md](docs/operations/test-environments.md) says how the other platforms' cells run.

## What to know before a change

- **Never touch a real display or bus.** Tests start their own Xvfb, weston and `dbus-daemon`. Never point one at a `DISPLAY`, `WAYLAND_DISPLAY` or session bus in use, and never run the Windows tests on a desktop someone uses: they move the focus, inject input and change user settings.
- **Core and backends.** The core never calls a platform API. A backend answers every request through `mwinComplete`; a late answer carries its slot and generation (`src/answer.h`), never a pointer.
- **Shared logic takes plain values,** never a platform handle, so its tests run on every platform.
- **Linux libraries are opened at run time,** per context, into tables. Never call `libwayland-client`, `libxcb`, `libxkbcommon` or `libdbus-1` by name.
- **Web JavaScript** exists once, as `EM_JS` functions named `mwin*`; `tools/gen_web_glue.py` makes the wasm32-wasi imports.
- **Android.** A Java member reached through JNI needs a rule in `java/proguard-rules.pro`.
- **Limits.** Every bound on memory or work is a field of `mwinLimits` or a named `MWIN_*` constant, with a default.
- **Generated and vendored data** (`src/generated/`, `tools/gamepaddb/`, `tools/androidkeys/`, `protocols/`) changes as [development.md](docs/operations/development.md#vendored-data) says, never by hand.
- **Shared family files.** A file that also exists under `maul/files/` in the organization's `.github` repository, or that `maul/libraries.txt` there names for this library, is synced from it. Change it there first.

## Testing

- Test the contract on the test backend (`test/test_program.h`), and a backend against the platform's own reading of what it did, never its private state.
- Where a platform cannot be driven (XInput, Raw Input, GameController), test against a stand-in table of functions and say what is not exercised.

## Pull requests

Scopes: `core`, `window`, `monitor`, `input`, `text`, `gamepad`, `clipboard`, `drop`, `services`, `system`, `access`, `test-backend`, `win32`, `macos`, `ios`, `android`, `wayland`, `x11`, `linux`, `web`, `generator`, `build`, `bench`, `family`.
