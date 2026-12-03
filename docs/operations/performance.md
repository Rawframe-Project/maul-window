# Performance

How fast Maul Window does its work next to the libraries a program would otherwise use for the same work, SDL3 and GLFW, and the targets it holds itself to. `tools/compare/` measures it against them.

- [What is compared](#what-is-compared)
- [Running the comparison](#running-the-comparison)
- [Results](#results)
- [Targets](#targets)

## What is compared

Each library has a harness of its own (`tools/compare/compare_maul.c`, `compare_sdl3.c`, `compare_glfw.c`), a program that runs that library's loop as a game would. Once a frame, after the library has read the window system and the program has drained what it reported, the harness calls the shared driver (`tools/compare/bench.h`), which times the frames. Input comes from the injector (`tools/compare/inject.c`), a separate process that feeds it through the window system's own paths, so that each library reads it as it reads a user's and none of the injector's work falls in a timed frame. The cases:

| Case | What one step is | Window systems |
|---|---|---|
| `frame` | One frame with one window shown and nothing happening: the library's own cost a frame. | X11, Wayland |
| `create` | A 1280 by 1024 window made, shown and destroyed, from the call until the library says it shows: Maul Window's `mwin_eventShown`, SDL's `SDL_CreateWindow` returning (it waits for the window to map, or for its first configure), GLFW's `glfwCreateWindow` returning (the same). | X11, Wayland |
| `keys` | 32 key events, 16 letter keys pressed and released through XTEST and waiting before a frame: the frame after them, less a frame after nothing. | X11 |
| `mouse` | 32 pointer motions through XTEST, timed the same way. | X11 |
| `pad` | 16 button changes of a raw joystick made through `/dev/uinput`, timed the same way. | X11 |
| `lookup` | A gamepad's mapping found in the library's database by bus, vendor, product and version: 48 devices both databases hold and 16 neither does. | none |

Frames with a batch alternate with frames without one, 400 of each, and the result is the difference of their medians over the batch's events. Each case also prints how many of a batch's events the library reported. Motions may be merged; no library merged any. A key press's text is worked out by every library. SDL is Release with its own flags, with the video and gamepad subsystems on, as a game's are, so its pump reads its joysticks too; GLFW is Release with its own flags, windows without a graphics context (`GLFW_NO_API`), and it reads a joystick when the program asks, which the pad case does once a frame. Maul Window is built from the checkout as it ships.

GLFW looks a mapping up only for a connected joystick, so it has no lookup step. SDL's `SDL_GetGamepadMappingForGUID` hands back a string the program frees, which its step does: the lookup a program can make. Maul Window's step is `mwinFindPadMapping`, which the backends call.

## Running the comparison

```sh
tools/compare/run.sh             # every case; writes out/compare/results.txt
tools/compare/run.sh 'frame'     # the cases whose name matches
COMPARE_WRAP="valgrind --tool=callgrind" tools/compare/run.sh keys   # where the time goes
```

It runs on Linux (on Windows, in the workspace's WSL distribution through its `tools/linux.sh`) with clang 20. It starts a private Xvfb and headless weston through the display fixture (`tools/test_display.sh`) and a private session bus with nothing to start on demand, and stops them at the end. No harness reaches the user's display or buses. Run it on a quiet machine, through the workspace's heavy-job wrapper. Timings are never a CI gate, and CI does not build `tools/compare/`. Every rival is fetched at a fixed commit in `tools/compare/CMakeLists.txt`. `tools/compare/pick_devices.py` picks the lookup's devices from both databases.

The pad case needs a writable `/dev/uinput` and the kernel's event devices in `/dev/input`. WSL 2's kernel has no `/dev/input`, so the case runs only on a Linux machine with them.

## Results

Recorded on an AMD Ryzen 9 9950X, Ubuntu 24.04 under WSL 2, clang 20, Release, while other jobs ran on the machine (load about 15): two runs, each cell the median time of a step. The ratio is Maul Window's time over the fastest rival's for the same step in the same run, so above 1 means Maul Window is slower.

| Case | Maul Window | SDL 3.4.20 | GLFW 3.5.1 | Ratio |
|---|---|---|---|---|
| frame, X11 | 0.44, 0.51 us | 0.79, 0.93 us | 0.53, 0.59 us | 0.84, 0.87 |
| frame, Wayland | 0.41, 0.42 us | 0.41, 0.42 us | 0.43, 0.43 us | 1.01, 1.01 |
| create, X11 | 332, 281 us | 3,995, 3,923 us | 1,159, 1,091 us | 0.29, 0.26 |
| create, Wayland | 70.6, 69.4 us | 566, 628 us | 87.4, 108 us | 0.81, 0.64 |
| keys, X11, an event | 1.19, 1.11 us | 2.43, 2.47 us | 1.18, 1.12 us | 1.00, 0.99 |
| mouse, X11, a motion | 0.86, 1.07 us | 2.59, 2.86 us | 0.75, 0.74 us | 1.15, 1.45 |
| pad, a button change | not measured | not measured | not measured | |
| lookup | 0.013, 0.013 us | 3.67, 3.56 us | none | 0.004, 0.004 |

Times moved by up to 50 % between runs, as other jobs came and went; the order of the libraries did not. The frame rows are from two later runs on the same machine, after [#560](https://github.com/Rawframe-Project/maul-window/issues/560) stopped an idle frame reading and dispatching the session bus; before it, an idle frame took 0.80 and 0.84 us on X11 and 0.66 and 0.71 us on Wayland, 1.13 to 1.44 times the fastest rival's. The mouse row is from two later runs on the same machine, after [#561](https://github.com/Rawframe-Project/maul-window/issues/561) stopped every motion arriving twice; before it, a motion took 1.76 and 1.78 us. [#568](https://github.com/Rawframe-Project/maul-window/issues/568) then read an XI2 motion's valuators once, where its bytes are checked, and handed XInput's events straight to the input; the row is from two runs after it, while a motion took 0.74 and 0.67 us between the two. Ten more runs of each in a row, alternating, put Maul Window's time over GLFW's at 1.10 to 1.29, median 1.22, before it and 0.93 to 1.19, median 1.14, after it, so the second run's 1.45 lies outside the runs' spread. On instructions, counted by callgrind in one run of the case (12,800 motions, every frame's polling included), Maul Window's event pump and event reads went from 32.8 M to 26.4 M, against 23.9 M for GLFW's `glfwPollEvents`. Of those, libxcb's reading of the events takes 14.6 M for Maul Window and 8.2 M for GLFW, more than the whole gap: an XI2 motion carries the device's valuators and is larger than the core motion of 32 bytes GLFW reads, and Maul Window reads XI2 for smooth scrolling, pens and touch. The Wayland create row is from two later runs, after [#562](https://github.com/Rawframe-Project/maul-window/issues/562) stopped drawing the frame's caption and margins whole; before it, a window took 464 and 441 us. [#572](https://github.com/Rawframe-Project/maul-window/issues/572) then kept the frame's buffers for every window of one scale and theme, so a new window draws none, and the row is from two runs after it; between the two, a window took 132 and 133 us. The keys row is from two later runs, after [#563](https://github.com/Rawframe-Project/maul-window/issues/563) asked libxkbcommon for a press's symbol once; before it, a key event took 1.81 and 1.78 us. Ten more runs in a row put Maul Window's time over GLFW's at 0.89 to 1.10, median 1.04, so the 1.20 then in this row lay outside the runs' spread and the target was not met on time. On instructions, counted by callgrind in one run of the case (6,400 presses, every frame's polling included), Maul Window's event pump and event reads take 32.7 M and GLFW's `glfwPollEvents` 42.2 M. Those counts leave out the clock: under valgrind each reading of it is a call into the kernel, and counted so, Maul Window read it 32,867 times in the case, twice for each key event and five times a frame, where a reading natively costs about 22 ns. Reading it once a pump for the pump's events, again only for an event stamped later, and once for the deadlines after them took that to 3,983, and the keys and X11 frame rows are from two runs after it. Ten runs of each side in a row, alternating, put Maul Window's key event at a median 1.30 us before it and 1.06 us after, against 1.20 us for GLFW's both times, and its time over GLFW's at 0.92 to 1.25, median 1.00, before and 0.66 to 1.07, median 1.00, after; an idle X11 frame went from 0.88 to 1.04 of GLFW's, median 0.97, to 0.82 to 1.09, median 0.87.

## Targets

Maul Window aims to be no slower than the fastest rival doing the same work on the same machine.

| Target | Met | Issue |
|---|---|---|
| An idle frame no slower than the fastest rival's | Yes (0.84 to 1.01) | |
| Making a window no slower than the fastest rival | X11 yes (0.29, 0.26), Wayland yes (0.81, 0.64) | |
| A key event no slower than the fastest rival's | Yes (1.00, 0.99; ten runs 0.66 to 1.07, median 1.00), at 0.78 of GLFW's instructions | |
| A pointer motion no slower than the fastest rival's | No (1.15, 1.45; ten runs 0.93 to 1.19, median 1.14), at 1.11 times GLFW's instructions: the extra is libxcb reading XI2 events, kept for smooth scrolling, pens and touch | [#568](https://github.com/Rawframe-Project/maul-window/issues/568) |
| A raw gamepad's button change no slower than the fastest rival's | Not measured | |
| A mapping lookup no slower than the fastest rival's | Yes (0.004) | |

When a change moves a row, run `tools/compare/run.sh` for its cases, quote both runs in the pull request, and record the row here.
