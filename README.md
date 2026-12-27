<h1 align="center">Maul Window</h1>

<p align="center"><b>Windows, input and gamepads in C, with one answer for every request.</b><br>
Windows, macOS, Linux, iOS, Android and the web, under one contract.<br>
For games, engines and editors. MIT.</p>

<p align="center">
<a href="https://github.com/Rawframe-Project/maul-window/actions/workflows/ci.yml"><img src="https://github.com/Rawframe-Project/maul-window/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
<a href="https://github.com/Rawframe-Project/maul-window/releases"><img src="https://img.shields.io/github/v/release/Rawframe-Project/maul-window?color=ff7a1a" alt="Release"></a>
<a href="LICENSE"><img src="https://img.shields.io/github/license/Rawframe-Project/maul-window?color=565d65" alt="License: MIT"></a>
<a href="https://scorecard.dev/viewer/?uri=github.com/Rawframe-Project/maul-window"><img src="https://api.scorecard.dev/projects/github.com/Rawframe-Project/maul-window/badge" alt="OpenSSF Scorecard"></a>
</p>

<p align="center"><img src="docs/media/desk.webp" width="100%" alt="Three monitors on a steel desk in a dark room. The middle one goes black, and the window it showed moves to the right one. The left one lists what the library reported. When the middle monitor comes back, the window fills it."></p>

<p align="center"><a href="docs/user/getting-started.md">Get started</a> · <a href="docs/README.md">Documentation</a> · <a href="https://rawframe-project.github.io/maul-window/api.html">API reference</a></p>

The middle monitor is unplugged. The library reports it, the program asks for its window on the monitor on the right, and every request gets its answer. The left screen lists the records in the order they came. This is a real run on the library's headless test backend; the desk is rendered in Blender, and the window shows a clip of [Maul3D](https://github.com/Rawframe-Project/maul3d).

## No key gets stuck

<img src="docs/media/keys.webp" width="100%" alt="A keyboard in front of a screen. Four keys go down and the screen counts 04 keys held. Then another program's window takes the focus. The four keys are still pressed and lit, but the count drops to 00.">

Four keys are down when another program takes the focus, and it will be the one that hears them go up. Many games keep running into the wall from here on. Maul Window puts one record into the stream, `mwin_eventInputStateReset`, and from then on no key counts as held. The records and the count come from a run on the test backend, and Blender drew the keyboard and the screen.

## See it move

<table>
<tr>
<td width="50%"><img src="docs/media/gamepad.webp" width="100%" alt="A gamepad seen from above. Its sticks circle, its triggers fill, and each button lights up orange with its place named below: south, east, north, west. Then it rumbles."><br><b>Gamepads.</b> Buttons by where they are, not by the letter printed on them. Sticks, triggers, rumble and motion.</td>
<td width="50%"><img src="docs/media/text.webp" width="100%" alt="A text field in which Hello is typed, then a Japanese word is composed: the letters turn to kana and then to kanji, underlined in orange until the word is chosen. The records are listed below."><br><b>Text and input methods.</b> What is being composed comes apart from what is typed, so a field can show both.</td>
</tr>
<tr>
<td width="50%"><img src="docs/media/pen.webp" width="100%" alt="A pen writes the word MAUL. The strokes are thick where it presses hard and thin where it is light, and a bar shows the pressure."><br><b>Pens and touch.</b> Pressure, tilt, eraser and side button, and every finger with its own id.</td>
<td width="50%"><img src="docs/media/drop.webp" width="100%" alt="Three files are dragged into a level editor. The window lights up while they are over it, and lists them by name and path when they are dropped."><br><b>Drag and drop.</b> Files and text, reported while they are over the window and when they fall.</td>
</tr>
</table>

These four show what a program received on the test backend, drawn by a small script.

## Every request gets one answer

<img src="docs/media/answers.svg" width="100%" alt="The records after a monitor is unplugged, in order: monitor removed, display changed, scale changed, moved, position request completed, resized, pixel size changed, size request completed. What changed comes first, then the answer.">

Ask a platform to resize a window and it may do so now, later, differently or not at all. Maul Window makes that one rule: a call returns at once, what changed is reported in order, and then exactly one record says how the request ended: done, denied, unsupported, or one of four other reasons. A program never waits for something that is not coming.

```c
// Ask now. The answer comes later, in the stream.
bool ok = mwinWindow_RequestSize(context, window, (mwinSize){1280, 720}, &resize) == mwin_success;

// Each frame, read what happened, in order.
mwinEvent event;
while (mwinContext_NextEvent(context, &event) == mwin_success)
{
    if (event.kind == mwin_eventRequestCompleted &&
        event.data.completion.request.index1 == resize.index1 &&
        event.data.completion.request.generation == resize.generation)
    {
        bool done = event.data.completion.outcome == mwin_outcomeDone; // or denied, unsupported, ...
    }
}
```

[Windows and monitors](docs/user/windows.md) has the rest. On the test backend a program's window logic runs on any machine, with no screen at all; [Testing a program](docs/user/testing.md) shows how.

## What is inside

- **Windows** with modes, styles, owned windows and popups. A program can draw its own title bar and keep the platform's moving, resizing and snap layouts.
- **Monitors** with their scale, refresh rate and HDR facts, as they come and go.
- **Input**: keys by place and by meaning, text and input methods, mouse, touch and pens.
- **Gamepads** by where their buttons are, through the platform or SDL_GameControllerDB, with rumble and motion.
- **Services**: clipboard, drag and drop, file dialogs, message boxes, keeping the display awake, and the user's theme, power and languages.
- **Handles** for a GPU surface, and hooks for accessibility adapters.

The library starts no threads and calls no function of yours to deliver an event. Its memory is fixed when the context is made, and what other programs hand over is checked first.

## How fast is it?

<img src="docs/media/benchmark.svg" width="100%" alt="Maul Window against SDL 3.4.20, linux: look up a gamepad&#x27;s buttons 0.013 to 3.67 µs, open a window, X11 332 to 3,995 µs, open a window, Wayland 70.6 to 566 µs, a mouse move 0.86 to 2.59 µs, a key press 1.19 to 2.43 µs, a quiet frame, X11 0.44 to 0.79 µs, a quiet frame, Wayland 0.41 to 0.41 µs. Maul Window against GLFW 3.5.1, linux: open a window, X11 332 to 1,159 µs, open a window, Wayland 70.6 to 87.4 µs, a quiet frame, X11 0.44 to 0.53 µs, a quiet frame, Wayland 0.41 to 0.43 µs, a key press 1.19 to 1.18 µs, a mouse move 0.86 to 0.75 µs.">

Each heading is one match. The bar runs to the side of the winner, orange for Maul Window and grey for the rival, and the two times stand on the right. The bars are on a logarithmic scale and stop at 100 times: read the factors, not the lengths. Each library ran its own loop on Linux under WSL 2, on a private display, with the same input.

- **Ahead:** opening a window, and looking up in the database which button of a gamepad is which.
- **Behind:** a mouse move beside GLFW, since Maul Window also reads the events for smooth scrolling, pens and touch.
- **Even:** a key press beside GLFW, and a quiet frame on Wayland beside SDL.

The times are the first of two runs, taken while other jobs ran. They moved by up to 50% between runs, but the order of the libraries did not. The [performance page](docs/operations/performance.md) has the method, both runs of every case and the open targets.

## Quick start

Maul Window is below 1.0: a release may still change the API, and the [changelog](CHANGELOG.md) says what changed.

You need CMake 3.25 and GCC 14, Clang 19, Apple Clang, or `clang-cl` on Windows. On Ubuntu 24.04:

```sh
sudo apt install git cmake gcc-14 pkg-config libwayland-dev wayland-protocols libxkbcommon-dev \
    libxkbcommon-x11-dev libxcb1-dev libxcb-randr0-dev libxcb-xkb-dev libxcb-cursor-dev \
    libxcb-render0-dev libxcb-xinput-dev libxcb-xtest0-dev libxcb-xfixes0-dev xvfb weston
export CC=gcc-14
```

Then, everywhere:

```sh
git clone https://github.com/Rawframe-Project/maul-window.git
cd maul-window
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build
./build/sample_window
cmake --install build --prefix /path/to/prefix
```

On Windows, add `-T ClangCL` to the first `cmake` line, `--config Release` to the build and the install, and `-C Release` to `ctest`. Visual Studio needs its component "C++ Clang tools for Windows" for that.

If a `build/` folder was already configured with GCC 13, Ubuntu's own compiler, delete it first; it keeps the old compiler.

```cmake
find_package(maul-window REQUIRED CONFIG)
target_link_libraries(app PRIVATE maul-window::maul-window)
```

pkg-config knows it as `maul-window`. Your own code can be C17 or C++17. The build fetches [Maul Unicode](https://github.com/Rawframe-Project/maul-unicode), its one dependency, unless it is installed.

| Platform | Oldest supported |
|---|---|
| Windows | Windows 10 1703 |
| macOS | macOS 11 |
| Linux | Wayland or X11, chosen when the program starts |
| iOS | iOS 15 |
| Android | Android 11 |
| The web | current browsers, with Emscripten or Clang's `wasm32-wasi` |

CI builds and tests every one of them: iOS in the simulator, Android in the emulator, the web in headless Chrome.

## Learn more

[Getting started](docs/user/getting-started.md) · [Windows and monitors](docs/user/windows.md) · [Input](docs/user/input.md) · [Gamepads](docs/user/gamepads.md) · [Clipboard and drops](docs/user/clipboard-and-drops.md) · [Services](docs/user/services.md) · [Platforms](docs/user/platforms.md) · [How it works](docs/internals/overview.md) · [Developing it](docs/operations/development.md)

Maul Window belongs to the Maul family of standalone C libraries. [Maul RHI](https://github.com/Rawframe-Project/maul-rhi) draws in the windows it makes, though any graphics API works.

## Contributing

Issues are welcome. Pull requests are accepted for issues a maintainer has approved; see [CONTRIBUTING.md](https://github.com/Rawframe-Project/.github/blob/main/CONTRIBUTING.md). Maul Window is developed with AI coding agents, directed and reviewed by its maintainers; outside contributions follow the [AI policy](https://github.com/Rawframe-Project/.github/blob/main/AI_POLICY.md).

## License

[MIT](LICENSE), with parts of others in it, whose texts are in [LICENSES/](LICENSES):

- **Linux and Windows:** the mappings of [SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB), zlib license. A few small parts of the gamepad code on Linux, Windows, Apple's systems and Android follow [SDL](https://github.com/libsdl-org/SDL), same license; `LICENSES/Zlib-SDL.txt` names them.
- **Android:** a table made from Android's key layout and key codes, Apache License 2.0. The steps that turn a pen's tilt are [Chromium](https://chromium.googlesource.com/chromium/src)'s, BSD 3-Clause.
- **Linux with Wayland:** code made from fifteen Wayland protocols, under MIT and similar licenses.

If you pass the library on, as source or inside a program, pass on `LICENSE` and the texts for its platform. An installed copy has them all in `share/licenses/maul-window/`.
