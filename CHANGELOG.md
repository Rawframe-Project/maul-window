# Changelog

All notable changes to this project are recorded here, grouped as
Added, Changed, Fixed, Removed and Security. The project uses
[Semantic Versioning](https://semver.org/). Before 1.0.0, any release
may change the API, the ABI and the behavior.

## [0.19.3](https://github.com/Rawframe-Project/maul-window/compare/v0.19.2...v0.19.3) (2027-01-01)

On Windows a program in full screen, or in a window without decoration, can
be minimized from outside, as by Windows + M. Under GNOME on X11 a
maximized window stays so in the last cases known in which it did not, and
on Wayland a window back from full screen fits the monitor it is on. A
program needs no change, and the other systems are as they were.

Known: up to GTK 4.18.3, under Mutter on X11, a maximized window that is in
full screen as its decoration changes can leave full screen for a moment,
which its program is not told
([#759](https://github.com/Rawframe-Project/maul-window/issues/759)). A
window made windowed by a program or an extension within a tenth of a
second after it was put into its frame is maximized once more, and so is
one that the user makes windowed within half a second, as wide as its own
size and lower by its title bar or less. Under KWin on X11 a window made
minimized ignores another mode asked for in the same frame
([#745](https://github.com/Rawframe-Project/maul-window/issues/745)). On
X11 a keyboard request that waits can bring back a window the user
minimized meanwhile
([#738](https://github.com/Rawframe-Project/maul-window/issues/738)). On
Wayland another size that the compositor gives a windowed window in the
half second after the program asked for one is not taken, unless the window
is tiled or the user resizes it. A pen that the system takes away, as for a
palm, is told as lifted
([#752](https://github.com/Rawframe-Project/maul-window/issues/752)). On
iOS a window keeps the focus while the app is not active
([#748](https://github.com/Rawframe-Project/maul-window/issues/748)). On
Windows a new window's state has no place until the window first moves
([#734](https://github.com/Rawframe-Project/maul-window/issues/734)). On
Android 16 a program that targets API 36 gets no back key unless its
manifest sets `android:enableOnBackInvokedCallback` to `false`
([#732](https://github.com/Rawframe-Project/maul-window/issues/732)). On
Android a keyboard the user closed can come back when they look at the
notifications just after
([#743](https://github.com/Rawframe-Project/maul-window/issues/743)).

Not tried: a GNOME desktop of a person's. Mutter ran on a virtual screen,
46 and 48 on X11 and 46 on Wayland
([#712](https://github.com/Rawframe-Project/maul-window/issues/712)). On
Windows the shell was asked to minimize the windows, on Windows Server
2025; the keys themselves, Windows + D, the taskbar's button and Windows 11
were not tried by hand. Nor were a window snapped to half the screen and
full screen on a second monitor as the decoration changes
([#758](https://github.com/Rawframe-Project/maul-window/issues/758)), and
two monitors on Wayland.

### Fixed

- Windows: the shell minimizes a window in full screen and one without
  decoration, as it does for Windows + M, and it comes back in its mode,
  size and place. Before, the shell left both where they were. A window
  without decoration now opens its system menu on Alt + Space and shows it
  in the taskbar
  ([#769](https://github.com/Rawframe-Project/maul-window/pull/769)).
- X11, under Mutter: a window with a least size, or a fixed ratio of width
  to height, stays maximized when it is hidden and shown again at once.
  Before, it could rarely come back windowed
  ([#766](https://github.com/Rawframe-Project/maul-window/pull/766)).
- X11, under Mutter: a window made maximized that is minimized at once
  comes back maximized. Before, it came back windowed
  ([#768](https://github.com/Rawframe-Project/maul-window/pull/768)).
- Wayland: a window back from full screen on a smaller monitor is no larger
  than that, where the compositor tells how much room there is. Before, it
  could keep a size asked for on the larger one
  ([#764](https://github.com/Rawframe-Project/maul-window/pull/764)).

## [0.19.2](https://github.com/Rawframe-Project/maul-window/compare/v0.19.1...v0.19.2) (2027-01-01)

Under GNOME, on X11 and on Wayland, a window keeps what its program gave
it. On X11 its decoration can be turned on or off without changing its
mode, size or place, and on Wayland a size asked for stays. A program
needs no change, and the other systems are as they were.

Known: under Mutter on X11 a window made maximized that is minimized and
given the keyboard in the same frame comes back windowed
([#753](https://github.com/Rawframe-Project/maul-window/issues/753)), and
one with a least size as large as its own, or with a fixed ratio, can
rarely come back windowed
([#756](https://github.com/Rawframe-Project/maul-window/issues/756)). Up
to GTK 4.18.3 a maximized window that is in full screen as its decoration
changes can leave full screen for a moment, which its program is not told.
A window shown maximized that the user makes windowed within half a
second, as wide as its own size and lower by its title bar or less, is
maximized once more. Under KWin on X11 a window made minimized ignores
another mode asked for in the same frame
([#745](https://github.com/Rawframe-Project/maul-window/issues/745)). On
X11 a keyboard request that waits can bring back a window the user
minimized meanwhile
([#738](https://github.com/Rawframe-Project/maul-window/issues/738)). On
Wayland another size that the compositor gives a windowed window in the
half second after the program asked for one is not taken, unless the
window is tiled or the user resizes it. Back from full screen on a smaller
monitor it can so be larger than that until the compositor names a size
once more
([#762](https://github.com/Rawframe-Project/maul-window/issues/762)). On
iOS a window keeps the focus while the app is not active
([#748](https://github.com/Rawframe-Project/maul-window/issues/748)). On
Windows a new window's state has no place until the window first moves
([#734](https://github.com/Rawframe-Project/maul-window/issues/734)). On
Android 16 a program that targets API 36 gets no back key unless its
manifest sets `android:enableOnBackInvokedCallback` to `false`
([#732](https://github.com/Rawframe-Project/maul-window/issues/732)). On
Android a keyboard the user closed can come back when they look at the
notifications just after
([#743](https://github.com/Rawframe-Project/maul-window/issues/743)).

Not tried: a GNOME desktop of a person's. Mutter ran on a virtual screen,
46 and 48 on X11 and 46 on Wayland
([#712](https://github.com/Rawframe-Project/maul-window/issues/712)). Nor
were a window snapped to half the screen and full screen on a second
monitor tried as the decoration changes
([#758](https://github.com/Rawframe-Project/maul-window/issues/758)).

### Fixed

- X11, under Mutter: a windowed window keeps its size and place when its
  decoration is turned on or off. Before, it became higher or lower by its
  title bar
  ([#757](https://github.com/Rawframe-Project/maul-window/pull/757)).
- X11, under Mutter: a window whose decoration changes keeps its mode, and
  gets one asked for just before or after. Before, it could come out
  windowed, or small in full screen
  ([#757](https://github.com/Rawframe-Project/maul-window/pull/757),
  [#763](https://github.com/Rawframe-Project/maul-window/pull/763)).
- X11, under Mutter: a window asked back to windowed after its decoration
  changed has its own size and place. Before, it could be nearly as large
  as the screen, or in its corner
  ([#757](https://github.com/Rawframe-Project/maul-window/pull/757)).
- Wayland: a size asked for is no longer undone by an older one that the
  compositor names late. Under Mutter a window sized while other windows
  came and went could jump back, and stay so
  ([#736](https://github.com/Rawframe-Project/maul-window/pull/736)).

## [0.19.1](https://github.com/Rawframe-Project/maul-window/compare/v0.19.0...v0.19.1) (2027-01-01)

On X11 under Mutter, GNOME's window manager, a window keeps its mode, its
size and its place: a maximized one fills the screen when it goes full
screen and shows maximized when it is made so, and a minimized one comes
back when asked. A program needs no change, and the other systems are as
they were.

Known: under Mutter a window whose decoration is turned on or off can come
out windowed when it is to be maximized, small in full screen, or its
title bar's height larger or smaller
([#751](https://github.com/Rawframe-Project/maul-window/issues/751)), and
one made maximized that is minimized and given the keyboard in the same
frame comes back windowed
([#753](https://github.com/Rawframe-Project/maul-window/issues/753)). A
window shown maximized that the user makes windowed within half a second,
as wide as its own size and lower by its title bar or less, is maximized
once more. Under KWin a window made minimized ignores another mode asked
for in the same frame
([#745](https://github.com/Rawframe-Project/maul-window/issues/745)). On
X11 a keyboard request that waits can bring back a window the user
minimized meanwhile
([#738](https://github.com/Rawframe-Project/maul-window/issues/738)). On
Wayland a size asked for can still be undone by one the compositor had
sent before
([#715](https://github.com/Rawframe-Project/maul-window/issues/715)). On
iOS a window keeps the focus while the app is not active
([#748](https://github.com/Rawframe-Project/maul-window/issues/748)). On
Windows a new window's state has no place until the window first moves
([#734](https://github.com/Rawframe-Project/maul-window/issues/734)). On
Android 16 a program that targets API 36 gets no back key unless its
manifest sets `android:enableOnBackInvokedCallback` to `false`
([#732](https://github.com/Rawframe-Project/maul-window/issues/732)). On
Android a keyboard the user closed can come back when they look at the
notifications just after
([#743](https://github.com/Rawframe-Project/maul-window/issues/743)).

Not tried: a GNOME desktop of a person's. Mutter 46 ran on a virtual
screen, as the other window managers did
([#712](https://github.com/Rawframe-Project/maul-window/issues/712)).

### Fixed

- X11, under Mutter: a maximized window without decoration fills the
  screen when it goes full screen, and has its own size when it is windowed
  after that. Before, it stayed as small as it was windowed
  ([#754](https://github.com/Rawframe-Project/maul-window/pull/754)).
- X11, under Mutter: a window made maximized, or maximized while it is
  hidden, shows maximized, also when it is hidden and shown again at once.
  Before, it could show windowed
  ([#754](https://github.com/Rawframe-Project/maul-window/pull/754)).
- X11, under Mutter: a minimized window is reported hidden, and comes back
  when a mode is asked for. Before, it was reported visible and stayed
  minimized. It gets the keyboard as it comes back
  ([#754](https://github.com/Rawframe-Project/maul-window/pull/754)).
- X11, under Mutter: a window shown a moment after it was hidden is where
  it was. Before, it could stand a title bar too high
  ([#754](https://github.com/Rawframe-Project/maul-window/pull/754)).
- X11, under Mutter: a window made minimized is hidden when asked to be.
  Before, the request could be lost
  ([#754](https://github.com/Rawframe-Project/maul-window/pull/754)).
- X11: a window that is full screen over maximized is maximized, not
  windowed, when the user takes it out of full screen
  ([#754](https://github.com/Rawframe-Project/maul-window/pull/754)).

## [0.19.0](https://github.com/Rawframe-Project/maul-window/compare/v0.18.6...v0.19.0) (2027-01-01)

On X11 a position asked for is now that of the window's content: a program
that made up for the title bar itself has to stop. On Windows a full
screen window keeps to its screen: when the resolution changes, when the
scale does, and when the user minimizes it. On Android the back key closes
the program's on-screen keyboard first, and on Android 16 the keyboard
comes when it is asked for.

Known: under Mutter, which is GNOME's, on X11 a window made maximized
shows windowed
([#740](https://github.com/Rawframe-Project/maul-window/issues/740)), and
a minimized one says that it is visible and may not come back when asked
([#741](https://github.com/Rawframe-Project/maul-window/issues/741)). Under
KWin a window made minimized ignores another mode asked for in the same
frame
([#745](https://github.com/Rawframe-Project/maul-window/issues/745)). On
X11 a keyboard request that waits can bring back a window the user
minimized meanwhile
([#738](https://github.com/Rawframe-Project/maul-window/issues/738)). On
Wayland a size asked for can still be undone by one the compositor had
sent before
([#715](https://github.com/Rawframe-Project/maul-window/issues/715)). On
Windows a new window's state has no place until the window first moves
([#734](https://github.com/Rawframe-Project/maul-window/issues/734)). On
Android 16 a program that targets API 36 gets no back key unless its
manifest sets `android:enableOnBackInvokedCallback` to `false`
([#732](https://github.com/Rawframe-Project/maul-window/issues/732)).

Not tried: a full screen window whose screen is unplugged or that lands on
another screen, a real screen of another scale, a real Android device, and
an X11 desktop of a person's: the window managers ran on a virtual screen
([#712](https://github.com/Rawframe-Project/maul-window/issues/712)).

### Changed

- **Breaking, X11:** a position asked for with `mwinWindow_RequestPosition`
  is that of the window's content, as the position the window reports
  always was, and no longer that of its frame. A decorated window lands
  higher and further left than before by its title bar and border: 20 to
  37 pixels higher under openbox, xfwm4, metacity, icewm and Mutter.
  Before, one put back at the place it had reported moved down each time.
  A program
  that took the frame off the position leaves that out now, and one that
  asks for 0, 0 puts the title bar above the screen's edge where the
  window manager lets it
  ([#737](https://github.com/Rawframe-Project/maul-window/pull/737)).

### Fixed

- X11: a window the user makes full screen or maximizes just as the
  program hides it has its own size and place again when it is shown.
  Before, it could come back as large as the screen. One hidden while the
  user still drags or resizes it comes back as it was before that
  ([#737](https://github.com/Rawframe-Project/maul-window/pull/737)).
- Windows: a full screen window covers its screen again when the
  resolution changes, when it lands on another screen, when it comes back
  from minimized, and when full screen is asked for again. Before, it kept
  its old size
  ([#729](https://github.com/Rawframe-Project/maul-window/pull/729)).
- Windows: a full screen window the user minimizes is reported minimized,
  and comes back full screen. Before, its mode stayed full screen, and one
  asked for minimized came back windowed
  ([#726](https://github.com/Rawframe-Project/maul-window/pull/726)).
- Windows: a maximized window that was minimized becomes windowed when
  asked to. Before, it came back maximized
  ([#726](https://github.com/Rawframe-Project/maul-window/pull/726)).
- Windows: a window's size and place in logical units follow a new scale
  also where its pixels stay the same, as full screen. Before, they kept
  the old scale's values. One minimized from windowed or maximized is told
  them as it comes back
  ([#733](https://github.com/Rawframe-Project/maul-window/pull/733)).
- Android 16: a keyboard asked for as the window gains the focus shows.
  Before, it did not about every second time, since Android dropped the
  request without a word
  ([#742](https://github.com/Rawframe-Project/maul-window/pull/742)).
- Android: the back key closes the on-screen keyboard the program asked
  for, also while the window accepts no text. Before, the program was
  asked to close and the keyboard stayed. A back key whose press the
  keyboard took asks nothing when it is let go
  ([#731](https://github.com/Rawframe-Project/maul-window/pull/731)).

## [0.18.6](https://github.com/Rawframe-Project/maul-window/compare/v0.18.5...v0.18.6) (2027-01-01)

An on-screen keyboard on Android stays when the user turns the phone. On
X11 and Wayland the mode a program asks for last holds, and showing a
window is answered once it is so, though the window manager or compositor
is late or the user changes the window meanwhile.

Known: on Wayland a size asked for can still be undone by one the
compositor had sent before
([#715](https://github.com/Rawframe-Project/maul-window/issues/715)). On
X11 a window the user makes full screen just as the program hides it can
come back as large as the screen
([#723](https://github.com/Rawframe-Project/maul-window/issues/723)). On
Windows a full screen window the user minimizes is reported occluded, but
its mode stays full screen
([#722](https://github.com/Rawframe-Project/maul-window/issues/722)), and
a maximized one that was minimized does not become windowed when asked to
([#721](https://github.com/Rawframe-Project/maul-window/issues/721)). On
Android the back key closes the keyboard only while the window also
accepts text
([#719](https://github.com/Rawframe-Project/maul-window/issues/719)).

Not tried: a real Android device and its back gesture, and the new tests
of requests in any order under a real window manager or compositor
([#712](https://github.com/Rawframe-Project/maul-window/issues/712)).

### Fixed

- Android: the on-screen keyboard is asked for again, with its purpose,
  when Android makes the activity anew, as it does when the screen turns.
  Before, it was lost, and a request made just then was answered done
  while no keyboard showed
  ([#717](https://github.com/Rawframe-Project/maul-window/pull/717)).
- Android: a keyboard the user closed stays closed until the program asks
  again. Before, it came back when the window had the focus again. Who
  turns the phone within three seconds of closing it still gets it back
  ([#717](https://github.com/Rawframe-Project/maul-window/pull/717)).
- Android: a keyboard asked for in `init` is answered done. Before, it was
  answered failed, although it showed
  ([#717](https://github.com/Rawframe-Project/maul-window/pull/717)).
- Windows: a program's own Raw Input registrations are given back: the
  mouse's once no window captures the cursor, the gamepads' as the context
  stops. Before, the program no longer got that input
  ([#703](https://github.com/Rawframe-Project/maul-window/pull/703)).
- X11: a request to show or hide a window is answered once it is shown or
  hidden, and denied when the window manager is half a second late.
  Before, it was answered as it was asked
  ([#710](https://github.com/Rawframe-Project/maul-window/pull/710)).
- X11: of focus requests for several windows, the last one holds. Before,
  an older one that waited for the window manager could take the keyboard
  back
  ([#710](https://github.com/Rawframe-Project/maul-window/pull/710)).
- X11: a mode asked for just after the user changed it holds, also when the
  user minimized the window. Before, it was answered done and lost. The
  answer may take up to half a second then
  ([#710](https://github.com/Rawframe-Project/maul-window/pull/710),
  [#725](https://github.com/Rawframe-Project/maul-window/pull/725)).
- Wayland: a window that leaves fullscreen or maximized has its own size
  again where the compositor leaves that to it. Before, it could stay as
  large as the screen
  ([#714](https://github.com/Rawframe-Project/maul-window/pull/714)).
- Wayland: a window minimized by the program or by the button of the
  library's own frame stays so in its state. Before, something the
  compositor had sent earlier could say that it was back
  ([#714](https://github.com/Rawframe-Project/maul-window/pull/714)).
- Wayland: a request to show a window that is not made yet is answered as
  it is made, and one to hide it is done. Before, the first was answered
  too early and the second was unsupported
  ([#714](https://github.com/Rawframe-Project/maul-window/pull/714)).
- Wayland: the launcher's activation token is taken from the environment
  once, before the program's `init`, and no longer as the first window
  shows, when other threads may read the environment
  ([#701](https://github.com/Rawframe-Project/maul-window/pull/701)).

## [0.18.5](https://github.com/Rawframe-Project/maul-window/compare/v0.18.4...v0.18.5) (2026-12-31)

A program can make its window hidden, set it up and show it right before
its first picture, and the window then has what was asked for it
meanwhile, on Windows, X11 and Wayland. On macOS a mode asked for while a
window is hidden is not tried yet
([#684](https://github.com/Rawframe-Project/maul-window/issues/684)).

Not tried: the window managers mutter and KWin.

### Fixed

- X11: a window hidden and shown keeps its mode, its place and whether it
  is always on top, and one made hidden shows in the mode it was made
  with. Before, it came back windowed, and a mode asked for while it was
  hidden was denied
  ([#685](https://github.com/Rawframe-Project/maul-window/pull/685)).
- X11: of two things asked of a window in one frame, or before the first
  frame of a slow start, the last one holds. Before, a window manager
  could lose one, such as a mode asked for right after the window was
  shown
  ([#685](https://github.com/Rawframe-Project/maul-window/pull/685)).
- X11: a window hidden as it goes fullscreen or maximized gets its own
  size back, and a place the window manager chooses, when it is windowed
  again. Before, it kept the screen's size and corner
  ([#685](https://github.com/Rawframe-Project/maul-window/pull/685),
  [#696](https://github.com/Rawframe-Project/maul-window/pull/696)).
- X11: a window that does not resize can be fullscreen under every
  window manager tried
  ([#685](https://github.com/Rawframe-Project/maul-window/pull/685)).
- Windows: a hidden window asked for a mode stays hidden and has that
  mode when it shows. Before, it showed itself at once
  ([#687](https://github.com/Rawframe-Project/maul-window/pull/687)).
- Windows: a window shown maximized or minimized is told so with
  `mwin_eventShown`, and its state says that it is visible
  ([#687](https://github.com/Rawframe-Project/maul-window/pull/687)).
- Windows: a dialog leaves the screen with its minimized owner and comes
  back with it. Before, it stayed there while its state said that it was
  hidden
  ([#687](https://github.com/Rawframe-Project/maul-window/pull/687)).
- Wayland: a window made hidden and shown later says that it is visible,
  and asks for the focus its launcher meant for it. Before, the request to
  show it was answered unsupported
  ([#694](https://github.com/Rawframe-Project/maul-window/pull/694)).
- Wayland: every request for a mode is answered. Before, one the
  compositor said nothing to, as sway does for a mode it refuses, waited
  for good
  ([#694](https://github.com/Rawframe-Project/maul-window/pull/694)).
- Wayland: a window asked for a size as it is made is made with it.
  Before, the request was denied. Asked to be minimized then, it is told
  that this is denied, where it was told done and opened all the same
  ([#690](https://github.com/Rawframe-Project/maul-window/pull/690)).

## [0.18.4](https://github.com/Rawframe-Project/maul-window/compare/v0.18.3...v0.18.4) (2026-12-29)

### Fixed

- Windows: a screen reader is told when the window's accessibility root is
  set, changed or taken away while the window has the focus. Before, a
  reader that had asked earlier stayed with the bare window until the user
  left it and came back
  ([#676](https://github.com/Rawframe-Project/maul-window/pull/676)).
- Windows: a window made hidden with the mode maximized or minimized shows
  in that mode. Before, it showed at its normal size
  ([#683](https://github.com/Rawframe-Project/maul-window/pull/683)).

## [0.18.3](https://github.com/Rawframe-Project/maul-window/compare/v0.18.2...v0.18.3) (2026-12-28)

### Fixed

- Windows: a program that stops while the user drags or sizes its file
  dialog ends at once. Before, it waited until the user let go
  ([#671](https://github.com/Rawframe-Project/maul-window/pull/671)).
- Windows: a file dialog closes while Windows asks something over it,
  such as whether to replace a file, when the program stops or asks for
  another dialog. Before, it stayed open until the user answered, and a
  program that had stopped did not end. The question is cancelled or
  answered No, never Yes
  ([#674](https://github.com/Rawframe-Project/maul-window/pull/674)).

## [0.18.2](https://github.com/Rawframe-Project/maul-window/compare/v0.18.1...v0.18.2) (2026-12-28)

### Fixed

- Windows: a program that stops, or closes the window, while the user
  drags or sizes that window does so at once. Before, it waited until
  the user let go, and a program that had closed the window got no frame
  until then
  ([#666](https://github.com/Rawframe-Project/maul-window/pull/666)).

## [0.18.1](https://github.com/Rawframe-Project/maul-window/compare/v0.18.0...v0.18.1) (2026-12-28)

Not tried yet on macOS: a display that falls asleep and wakes while a
program runs, and App Nap, which may slow the timer of a program nobody
sees ([#662](https://github.com/Rawframe-Project/maul-window/issues/662)).

### Fixed

- macOS 14 and later: a program gets its frames while the display
  sleeps, from a 60 Hz timer that steps in once the display link has
  been silent for a quarter of a second. Before, a program started then
  waited without a word until the display woke
  ([#661](https://github.com/Rawframe-Project/maul-window/pull/661)).

## [0.18.0](https://github.com/Rawframe-Project/maul-window/compare/v0.17.4...v0.18.0) (2026-12-27)

A window can have the color of a game's loading picture from the moment
it opens, before the game has a device to draw with.

This release is the first to install the license texts that go with the
library: its own, and those of SDL, Android, Chromium and the Wayland
protocols, parts of which it holds. Earlier releases lack them, though
they hold the same parts. A program that ships with this release or an
earlier one passes on, from `LICENSES/` here:

- `Zlib-SDL.txt` on every platform but the web;
- `Apache-2.0-android.txt` and `BSD-3-Clause-chromium.txt` on Android;
- `Wayland-protocols.txt` on Linux with the Wayland backend.

Not checked on a real iPhone or iPad: that a window with a `background`
shows no flash against the launch screen. It was read on the simulator
only; a window without one is black there as before.

### Added

- **Breaking:** `mwinWindowDef` has a new last field, `background`: the
  color a window shows until the program's first picture, as
  `0xRRGGBBAA` in sRGB with `AA` `0xFF`, or 0 for black as before. A
  game gives the color of its loading picture, which then comes without
  a jump. Windows, macOS, iOS and X11 show it, and the web behind the
  canvas; Wayland shows no window before the first picture, and on
  Android the activity's theme decides. Rebuild with the new header; a
  def from `mwinDefaultWindowDef` needs no other change
  ([#650](https://github.com/Rawframe-Project/maul-window/pull/650)).
- `mwinWindow_RequestBackground` changes that color later, for example
  to the game's own once the loading picture is gone. Wayland and
  Android answer unsupported
  ([#650](https://github.com/Rawframe-Project/maul-window/pull/650)).

### Fixed

- The install has `LICENSE` and the texts in `LICENSES/`, in
  `share/licenses/maul-window/`. Before, it had none. The files
  that hold steps of SDL's or Chromium's name them
  ([#658](https://github.com/Rawframe-Project/maul-window/pull/658)).
- X11 and the web: a new size no longer empties the window until the
  next picture. The X server keeps the picture and fills only what the
  size adds, and a canvas takes its new size in the frame that hears of
  it
  ([#650](https://github.com/Rawframe-Project/maul-window/pull/650)).
- The web: a page's own canvas that no style sizes keeps its size.
  Before, it grew at every frame where the pixel ratio was not 1, and
  stayed as large as the screen after fullscreen where it was. A window
  opened hidden on such a canvas has the canvas's size, no longer the
  def's
  ([#653](https://github.com/Rawframe-Project/maul-window/pull/653)).

## [0.17.4](https://github.com/Rawframe-Project/maul-window/compare/v0.17.3...v0.17.4) (2026-12-26)

### Fixed

- Windows and macOS: a new window is black until the program's first
  picture, as on X11 and iOS. Before, Windows showed it white and macOS
  in the system's window color, a flash before a game's first picture.
  On Windows a hidden window shown again and what a larger size adds
  are black too, where leftovers showed
  ([#646](https://github.com/Rawframe-Project/maul-window/pull/646)).
- Web: mouse buttons reach the program while the cursor is captured.
  Before, no press did: the page failed as it asked for a pointer
  capture under the lock, and a second button pressed or let go while
  another was held was taken as motion
  ([#640](https://github.com/Rawframe-Project/maul-window/pull/640)).
- Web: a mouse button pressed elsewhere on the page and let go over the
  canvas posts nothing, and one held when the browser takes the mouse
  is forgotten with `mwin_eventInputStateReset`. Before, the first
  posted a release with no press, and the second stayed held
  ([#638](https://github.com/Rawframe-Project/maul-window/pull/638)).
- Web: a pen that comes over the canvas already pressed lets go of its
  barrel button and lifts as it leaves. Before, it stayed down until it
  next came over the canvas
  ([#632](https://github.com/Rawframe-Project/maul-window/pull/632)).
- Windows: when a menu, a drag or another window takes the mouse while
  a button is held, `mwin_eventInputStateReset` follows, and a later
  release of that button posts nothing. Before, the button stayed held
  with no word of it
  ([#637](https://github.com/Rawframe-Project/maul-window/pull/637)).
- Windows: a pen that hovers off the client area, or is lifted past it,
  lets go of its barrel button there. Before, the button stayed held
  until the pen next hovered over the window
  ([#637](https://github.com/Rawframe-Project/maul-window/pull/637)).

## [0.17.3](https://github.com/Rawframe-Project/maul-window/compare/v0.17.2...v0.17.3) (2026-12-21)

### Fixed

- Windows: a pen that Windows takes from the window while it is down
  posts `mwin_eventPenButtonUp` if its barrel button is held, then
  `mwin_eventPenUp` where it last was. Before, nothing said that it was
  taken, and the program saw the pen down until its next contact. A
  pen's pressure is held from 0 to 1 and its tilts within 90 degrees
  ([#626](https://github.com/Rawframe-Project/maul-window/pull/626)).
- X11: a pen that is down when an input device comes or goes stays
  down, with its barrel button and its last pressure and tilt. Before,
  a stroke under way went on as a hover with no pressure until it
  lifted
  ([#623](https://github.com/Rawframe-Project/maul-window/pull/623)).

## [0.17.2](https://github.com/Rawframe-Project/maul-window/compare/v0.17.1...v0.17.2) (2026-12-05)

### Fixed

- Android: a pen's tilt is kept from upright to flat, and a pointer's
  position, orientation or scrolling that is not finite is read as 0,
  so a pen's tilts stay within 90 degrees and no NaN or infinity from
  the system reaches a record. Before, an eraser could report a tilt
  past 90 degrees, and values that were not finite passed straight
  through
  ([#610](https://github.com/Rawframe-Project/maul-window/pull/610)).
- Android: a gamepad axis read as NaN keeps its value, and a raw
  gamepad's axes are held from -1 to 1, as `mwinGamepad_GetRawAxes`
  promises. Before, NaN reached the program, posted again at every
  read, and a raw axis could leave its range
  ([#621](https://github.com/Rawframe-Project/maul-window/pull/621)).
- Wayland: a pen that leaves a window, or is removed, with its barrel
  button held posts `mwin_eventPenButtonUp` before it goes, and a
  release for a button not held posts nothing. Before, a compositor
  that sends no release when the pen moves to another surface, as the
  tablet protocol allows, left the window with the button down, and
  the late release came alone to the window the pen was over then
  ([#618](https://github.com/Rawframe-Project/maul-window/pull/618)).
- X11: an `Xft.dpi` resource whose fraction runs past about 46 digits
  is read as a fraction to its end. Before, the digits past that point
  counted as whole units and a second decimal point was taken, so
  `Xft.dpi: 0.000...0192` gave a scale of 2
  ([#615](https://github.com/Rawframe-Project/maul-window/pull/615)).

## [0.17.1](https://github.com/Rawframe-Project/maul-window/compare/v0.17.0...v0.17.1) (2026-12-05)

### Fixed

- Linux: `mwinShowMessageBox` answers `mwin_errorUnsupported`, without
  running zenity or kdialog, where neither `WAYLAND_DISPLAY` nor
  `DISPLAY` names a display. Before, with zenity installed and no
  display to open (an SSH session without X forwarding, a service),
  GTK exited as a box refused does, and the call answered
  `mwin_success` with Cancel, No or closed though nothing was shown,
  so a program reporting why it could not start never fell back to
  its standard error
  ([#607](https://github.com/Rawframe-Project/maul-window/pull/607)).

## [0.17.0](https://github.com/Rawframe-Project/maul-window/compare/v0.16.1...v0.17.0) (2026-12-04)

This release adds what a game engine asked for: borderless fullscreen
on a monitor the player picks, the system's time zone, and the motion
sensors of a phone or tablet. On Linux, the frame costs less when
nothing happens.

The iOS device check, that a window shows no flash against the launch
screen before its first frame, is waived by the owner for this
release, which ships on the iOS simulator suite: its iOS changes (the
time zone, and the device's motion, which starts only when a window
asks) leave the launch and the first frame alone.

### Added

- `mwinWindow_RequestFullscreen` asks for borderless fullscreen on a
  chosen monitor, and moves a fullscreen window from one monitor to
  another. The null monitor keeps the window's own, as
  `mwinWindow_RequestMode` does. A monitor that was unplugged returns
  `mwin_errorStale`. On X11 and Wayland, the window manager or
  compositor has the last word; iOS, Android and the web have one
  monitor
  ([#584](https://github.com/Rawframe-Project/maul-window/pull/584)).
- `mwinContext_GetTimeZone` gives the system's time zone as its IANA
  id (`Europe/Istanbul`), and `mwin_eventTimeZoneChanged` says it
  changed. Only the id: a time zone database such as Maul Locale's
  holds the rules. An id longer than `MWIN_TIME_ZONE_BYTES` (64), or
  not shaped like one, reads as none. On Windows before 10 1903 it is
  none. `mwinContext_SetTestTimeZone` sets it on the test
  backend. The event is a coalescing class of its own, so the bound
  on `notificationsPerWindow` is one higher: 85 for the default 16
  monitors and 8 gamepads, which the default 256 covers
  ([#585](https://github.com/Rawframe-Project/maul-window/pull/585)).
- Android, iOS and the web: `mwinWindow_RequestDeviceMotion` asks for
  the device's motion sensors, and `mwinContext_TakeDeviceMotion`
  takes the latest reading: the acceleration with gravity, the
  rotation rate, gravity alone, the attitude as a unit quaternion and
  the angle turned since the last take, with a `sensors` mask of the
  fields that hold a reading. Units and signs are a gamepad's, in the
  display's axes. The sensors run only while a visible window asks.
  Safari asks the user at the next tap or key; the desktops answer
  unsupported. `mwinContext_PostTestDeviceMotion` drives it on the
  test backend
  ([#588](https://github.com/Rawframe-Project/maul-window/pull/588)).

### Changed

- Linux: a pump with nothing to wait for no longer calls libdbus
  while the session bus is idle; it asks the bus's socket first
  ([#570](https://github.com/Rawframe-Project/maul-window/pull/570)).
- X11: raw mouse motion is selected only while a window holds the
  cursor captured, so the X server no longer sends it on every move
  ([#569](https://github.com/Rawframe-Project/maul-window/pull/569)).
- X11: a pump reads the clock once rather than for every event, and
  an event's valuators are read once. Each event keeps its own X
  server time, so the time between two events is unchanged
  ([#579](https://github.com/Rawframe-Project/maul-window/pull/579),
  [#580](https://github.com/Rawframe-Project/maul-window/pull/580)).
- X11 and Wayland: a key press asks libxkbcommon for its symbol once
  ([#576](https://github.com/Rawframe-Project/maul-window/pull/576),
  [#577](https://github.com/Rawframe-Project/maul-window/pull/577)).
- Wayland: the window frame drawn by Maul Window costs less to make.
  With the viewporter, the caption and margins are one pixel each,
  stretched, and windows of the same scale and theme share one set of
  frame buffers, about 19 KB at scale 1
  ([#573](https://github.com/Rawframe-Project/maul-window/pull/573),
  [#578](https://github.com/Rawframe-Project/maul-window/pull/578)).

### Fixed

- Windows: a Raw Input gamepad whose capabilities name wide usage
  ranges, up to all 65,536 usages of a page, is numbered in linear
  time. Before, such a device took seconds to add, and the pump
  stalled while it did
  ([#594](https://github.com/Rawframe-Project/maul-window/pull/594)).
- Web: a drop reads no more file names than `droppedFiles` allows, as
  every other platform does, and is marked truncated when it holds
  more. A script on the page that changed a drop's list of names
  could make one frame read billions of them
  ([#597](https://github.com/Rawframe-Project/maul-window/pull/597)).

## [0.16.1](https://github.com/Rawframe-Project/maul-window/compare/v0.16.0...v0.16.1) (2026-11-29)

### Changed

- Maul Window builds against Maul Unicode 1.3.1, which gives the
  results 1.2.0 gave (its Unicode data is still 18.0.0 and
  `MUNI_RESULTS_VERSION` stays 2), so nothing a program gets from
  Maul Window changes. The installed CMake config and pkg-config file
  ask for Maul Unicode 1.3.1, and a build on a machine with only an
  older Maul Unicode installed fetches 1.3.1 instead of using it. A
  program that builds Maul UI with Maul Window takes this release
  with Maul Unicode 1.3.1
  ([#566](https://github.com/Rawframe-Project/maul-window/pull/566)).

## [0.16.0](https://github.com/Rawframe-Project/maul-window/compare/v0.15.2...v0.16.0) (2026-11-29)

This release holds the API changes ruled on in the last review of the
headers before 1.0, so that the types 1.x keeps have no fixed ceiling
a program could outgrow.

The iOS device check, that a window shows no flash against the launch
screen before its first frame, is waived by the owner for this
release, which ships on the iOS simulator suite: its iOS changes (the
message box's answer and the input method's selection) leave the
launch and the first frame alone.

### Changed

- **Breaking:** `mwinShowMessageBox` reports which button answered
  the box as an `mwinMessageAnswer` in `answerOut`, instead of
  `bool* acceptedOut`. The answers are `mwin_answerOk`,
  `mwin_answerCancel`, `mwin_answerYes`, `mwin_answerNo`, and
  `mwin_answerClosed` for a box closed without a button. A program's
  old `accepted` is `answer == mwin_answerOk || answer ==
  mwin_answerYes`. A closed Yes/No box no longer reads as No. On
  Windows, Escape and the close button answer Cancel, or OK in a box
  with OK alone, and a Yes/No box offers neither. On X11, Escape and
  the close button answer `mwin_answerClosed`. On macOS a modal session
  ended without a button, and on iOS an alert the system takes away,
  answer `mwin_answerClosed`
  ([#554](https://github.com/Rawframe-Project/maul-window/pull/554)).
- **Breaking:** `mwinLimits.textBytesPerWindow` is a `uint32_t`
  instead of a `uint16_t`, so a window can take more than 64 KiB of
  text. Because the limit also bounds a single commit or composition,
  a long paste or dictation from an Android keyboard no longer becomes
  a reset. The default stays 4,096. `MWIN_MAX_TEXT_BYTES_PER_WINDOW`
  (0x7FFFFFFE) names the limit's bound, and `mwinRun` refuses a value
  past it with `mwin_errorLimit`. A program that keeps the limit in a
  16-bit variable widens it
  ([#556](https://github.com/Rawframe-Project/maul-window/pull/556)).
- **Breaking:** a raw gamepad's controls are read by number, as many
  as it has, up to two new limits: `mwinLimits.rawButtonsPerGamepad`
  (64 by default) and `rawAxesPerGamepad` (16 by default). Before, a
  raw pad gave at most 32 buttons and 16 axes, in
  `mwinGamepadState`.
  - `mwinGamepadState` holds only a mapped pad's controls, and is all
    0 for a raw pad.
  - `mwinGamepad_GetRawButtons` and `mwinGamepad_GetRawAxes` read a
    raw pad's controls by number.
  - `mwinGamepadInfo.rawButtonCount` and `rawAxisCount`, now
    `uint32_t`, say how many controls it has, within the limits.
  - Button and axis records name a raw control by number past 32 and
    16.
  - `MWIN_GAMEPAD_RAW_BUTTONS` and `MWIN_GAMEPAD_RAW_AXES` are gone.
  - On the test platform, `mwinGamepad_SetTestButton` and
    `mwinGamepad_SetTestAxis` take any number.

  A program that read a raw pad from `mwinGamepadState` reads it with
  the new calls instead
  ([#557](https://github.com/Rawframe-Project/maul-window/pull/557)).
- Every platform reads every control a raw gamepad has, so raising
  the two limits reaches them all. Before, a platform read at most a
  fixed number of controls of its own:
  - Linux and Windows: 64 buttons, 16 axes and 4 hats;
  - Windows: also only the first 32 Button and 32 Generic Desktop
    capabilities of a pad's descriptor;
  - Android: 16 axes;
  - the web: 32 buttons and 16 axes.

  On Linux, a raw pad's axes past the hats' codes (`ABS_MISC` and up)
  are now reported, numbered as SDL numbers them, before the axes of
  its hats
  ([#558](https://github.com/Rawframe-Project/maul-window/pull/558)).

### Fixed

- On iOS and macOS, an input method's selected range that does not lie
  within its marked text is taken as the caret at the end of the text.
  Before, a range near the end of `NSUInteger`'s span wrapped: the
  preedit record's selection was one the input method never gave, and
  on iOS, replacing that range ended the program with
  `NSRangeException`. A third-party keyboard or input method can hand
  over such a range
  ([#548](https://github.com/Rawframe-Project/maul-window/pull/548),
  [#550](https://github.com/Rawframe-Project/maul-window/pull/550)).
- On macOS, a drop reads the file URLs of at most `droppedFiles`
  items, the files the drop can deliver, and is marked truncated past
  them. Before, it read every item of the drag's pasteboard on the
  main thread, however many the dragging program put in
  ([#546](https://github.com/Rawframe-Project/maul-window/pull/546)).
- On Wayland, a keymap the compositor hands over no longer ends the
  program with SIGBUS when its size claims more than its file holds,
  or when the compositor shrinks the file while the library reads it.
  A keymap past the new `MWIN_MAX_KEYMAP_BYTES` (4 MiB, in `input.h`)
  is left out, and the layout stays as it was. Before, an unsealed
  sparse file of a few GiB made the library copy all of it
  ([#531](https://github.com/Rawframe-Project/maul-window/pull/531),
  [#536](https://github.com/Rawframe-Project/maul-window/pull/536),
  [#542](https://github.com/Rawframe-Project/maul-window/pull/542)).
- On Wayland, a compositor's huge scale or size no longer overflows.
  Before, a fractional scale near `UINT32_MAX` left theme cursors
  unshown, and a huge buffer scale or window size made the window's
  frame draw past its buffer. A configure size past what a window's
  size holds is taken as no size
  ([#535](https://github.com/Rawframe-Project/maul-window/pull/535)).
- On Wayland, a frame's wheel steps are summed in 64 bits, so a frame
  of several huge steps no longer overflows
  ([#539](https://github.com/Rawframe-Project/maul-window/pull/539)).
- On Wayland, a pen's pressure is held to 0..1 and its tilts within
  90 degrees of upright, as on X11. Before, the compositor's values
  passed through
  ([#541](https://github.com/Rawframe-Project/maul-window/pull/541)).
- On Wayland, a touch that goes down while 16 are already followed
  leaves `mwin_eventInputStateReset` in its place. Before, it was left
  out silently
  ([#544](https://github.com/Rawframe-Project/maul-window/pull/544)).

## [0.15.2](https://github.com/Rawframe-Project/maul-window/compare/v0.15.1...v0.15.2) (2026-11-28)

### Fixed

- On Android, a program whose activity declares `configChanges` now
  follows a change of the night mode that Android hands its activity
  instead of making it anew: the theme changes and
  `mwin_eventThemeChanged` comes. Before, the library read the changed
  configuration from the asset manager the activity started with,
  which Android leaves at the old configuration, so the theme stayed
  as it was; the scale read from the same configuration's density
  would have stayed too after a change of the display size. Programs
  that declare no `configChanges`, whose activity Android makes anew,
  were not affected
  ([#526](https://github.com/Rawframe-Project/maul-window/pull/526)).

## [0.15.1](https://github.com/Rawframe-Project/maul-window/compare/v0.15.0...v0.15.1) (2026-11-28)

The iOS device check, that a window shows no flash against the launch
screen before its first frame, is waived by the owner for this
release, which ships on the iOS simulator suite: its iOS changes (the
drop's loads and the input method's text) leave the launch and the
first frame alone.

### Fixed

- On X11, a reply or event from the X server whose lists or strings
  claim more bytes than it holds is no longer read past its end. This
  covers properties (the clipboard, a drop, a window's properties and
  a monitor's EDID), the monitor and output lists, the picture
  formats, the input device lists and the values of XInput events.
  Such a reply is taken as a request the server refused, and such an
  event is passed over. Before, the library read past the end of the
  buffer that held the reply
  ([#497](https://github.com/Rawframe-Project/maul-window/pull/497)).
- On X11, a context no longer crashes when the X server refuses the
  query for its input devices
  ([#497](https://github.com/Rawframe-Project/maul-window/pull/497)).
- On X11, a message box answers `mwin_errorPlatform`, and a context
  fails to start, when the server's setup does not hold a whole
  screen, instead of reading past the setup
  ([#497](https://github.com/Rawframe-Project/maul-window/pull/497)).
- On Android and iOS, a drop opens and copies, or loads, only the
  first `droppedFiles` documents a drag carries, and leaves the rest
  out, the drop marked truncated. iOS also stops loading text items
  once one has loaded, since only the first becomes the drop's text.
  Before, every document was copied into the application's storage,
  however many the dragging application put in the drag, and the
  program then got only the first `droppedFiles`
  ([#509](https://github.com/Rawframe-Project/maul-window/pull/509),
  [#518](https://github.com/Rawframe-Project/maul-window/pull/518)).
- On Android, a document left out of a drop or a file dialog's choice
  after its copy began, as when its application stops sending, no
  longer keeps its partial copy in the application's cache until the
  program starts again; a copy that ends unfinished removes its folder
  ([#512](https://github.com/Rawframe-Project/maul-window/pull/512)).
- On Android, macOS and iOS, an input method's commit or composition
  is converted into room set aside when the context is created,
  instead of memory taken at its own size on each keystroke; one past
  `textBytesPerWindow` comes as `mwin_eventInputStateReset` without
  being read, as on the other platforms. On Android, a drop's text
  past `dropBytes` is left out before it is read
  ([#515](https://github.com/Rawframe-Project/maul-window/pull/515),
  [#516](https://github.com/Rawframe-Project/maul-window/pull/516)).

## [0.15.0](https://github.com/Rawframe-Project/maul-window/compare/v0.14.0...v0.15.0) (2026-11-05)

The iOS device check, that a window shows no flash against the launch
screen before its first frame, is waived by the owner for this
release, which ships on the iOS simulator suite: its iOS changes leave
the launch and the first frame alone.

### Changed

- **Breaking:** `mwinMessageButtons` is now `mwinMessageChoice`, its
  constants `mwin_buttonsOk`, `mwin_buttonsOkCancel` and
  `mwin_buttonsYesNo` are now `mwin_choiceOk`, `mwin_choiceOkCancel`
  and `mwin_choiceYesNo`, and `mwinMessageBoxDef.buttons` is now
  `mwinMessageBoxDef.choice`. The type is a choice of one, but its
  plural name read as a set of flags, as every other plural type in
  the API is
  ([#489](https://github.com/Rawframe-Project/maul-window/pull/489)).
- **Breaking:** the test platform's `mwinGamepad_GetTestRumble` and
  `mwinGamepad_GetTestTriggerRumble` take `size_t* countOut` instead
  of `uint32_t* countOut`, as every other count the API reports is a
  `size_t`
  ([#490](https://github.com/Rawframe-Project/maul-window/pull/490)).
- Maul Window builds against Maul Unicode 1.2.0, which gives the
  results 1.1.2 gave, so nothing a program gets from Maul Window
  changes. The installed CMake config and pkg-config file ask for
  Maul Unicode 1.2.0, and a build on a machine with only Maul Unicode
  1.1.2 installed fetches 1.2.0 instead of using it
  ([#493](https://github.com/Rawframe-Project/maul-window/pull/493)).

### Fixed

- On Windows, a generic HID gamepad with more than 64 buttons down at
  once, such as a stick or button box of 128 whose toggle switches
  stay down, reads its buttons. Before, the library asked Windows'
  parser for the buttons down with room for 64, the parser refused,
  and the report's buttons were dropped: each button kept the state of
  the last report that listed 64 or fewer, and a press or a release in
  between was lost
  ([#495](https://github.com/Rawframe-Project/maul-window/pull/495)).

## [0.14.0](https://github.com/Rawframe-Project/maul-window/compare/v0.13.0...v0.14.0) (2026-11-05)

The iOS device check, that a window shows no flash against the launch
screen before its first frame, is waived by the owner for this
release, which ships on the iOS simulator suite: its iOS changes leave
the launch and the first frame alone.

### Changed

- **Breaking:** the constants of `mwinMouseButton`, the kind a button
  record names, are now `mwin_mouseButtonLeft`,
  `mwin_mouseButtonRight`, `mwin_mouseButtonMiddle`,
  `mwin_mouseButtonBack` and `mwin_mouseButtonForward`, with the same
  values; they were `mwin_buttonLeft`, `mwin_buttonRight`,
  `mwin_buttonMiddle`, `mwin_buttonBack` and `mwin_buttonForward`.
  Those names did not say they were the mouse's, and they agree with
  the held-button flags `mwin_mouseLeft` to `mwin_mouseForward` for
  left and right only: a program that tested
  `pointer.buttons & mwin_buttonMiddle` tested left and right, with no
  warning
  ([#485](https://github.com/Rawframe-Project/maul-window/pull/485)).
- Maul Window builds against Maul Unicode 1.1.2, which gives the
  results 1.0.0 gave, so nothing a program gets from Maul Window
  changes. The installed CMake config and pkg-config file ask for
  Maul Unicode 1.1.2, and a build on a machine with only Maul Unicode
  1.0.0 installed fetches 1.1.2 instead of using it
  ([#482](https://github.com/Rawframe-Project/maul-window/pull/482)).

## [0.13.0](https://github.com/Rawframe-Project/maul-window/compare/v0.12.0...v0.13.0) (2026-11-05)

The iOS device check, that a window shows no flash against the launch
screen before its first frame, is waived by the owner for this
release, which ships on the iOS simulator suite: its iOS changes leave
the launch and the first frame alone.

### Changed

- **Breaking:** on macOS, iOS and Android, a drop with a text item
  after the first is now marked truncated; before, that text was
  passed over and the drop was not marked. On macOS, the drop is read
  item by item: an item that carries a file URL gives a file, the
  first other item that carries a string gives the drop's text, and
  any other item, such as an image or a promised file, is left out and
  marks the drop truncated, as does a file URL that is not a file's or
  whose path is not UTF-8. An item that carries a file URL no longer
  gives the drop text as well. A drag's contents follow the same
  reading. On Android, a drop whose text found no room for its UTF-8
  copy is marked truncated too. The web is unchanged
  ([#461](https://github.com/Rawframe-Project/maul-window/pull/461)).
- **Breaking:** on Android, a drag that enters the window while the
  last drop's documents are still copied supersedes that copy. The
  last drop is posted at once, with the documents already whole and
  marked truncated, and the new drag's records follow. Before, the
  window refused every drag while a copy went on, and did not report
  it: a document whose provider keeps sending a few bytes now and then
  held its drop, and the window took no other drag until the program
  destroyed the window. A drag elsewhere on the device leaves the copy
  alone
  ([#458](https://github.com/Rawframe-Project/maul-window/pull/458)).

### Fixed

- `MWIN_NODISCARD` gives `[[nodiscard]]` in C under GCC 14, whose C23
  mode reports `__STDC_VERSION__` as `202000L`. Before, it expanded to
  nothing there, so no GCC build warned when a program dropped a
  status a function returns
  ([#465](https://github.com/Rawframe-Project/maul-window/pull/465)).

## [0.12.0](https://github.com/Rawframe-Project/maul-window/compare/v0.11.0...v0.12.0) (2026-11-04)

The iOS device check, that a window shows no flash against the launch
screen before its first frame, is waived by the owner for this
release, which ships on the iOS simulator suite: its iOS changes leave
the launch and the first frame alone.

### Changed

- **Breaking:** `mwinRequest_GetDialogFiles` takes a `truncatedOut`
  argument after `countOut`. A dialog choice holding a file the
  platform cannot give as a path now completes done with the other
  paths and marked truncated; before, the whole dialog failed. Such a
  file is a path that is not UTF-8, a portal's choice that is no local
  file, an item with no file system path on Windows, or a document
  Android could not read or copy. A choice where no chosen file can be
  given as a path still fails. A choice past the `dialogFiles` or
  `dialogBytes` limits is still too large as a whole
  ([#452](https://github.com/Rawframe-Project/maul-window/pull/452)).
- **Breaking:** on Android, a drop of a document address the program
  cannot be granted no longer ends the program; before,
  `requestDragAndDropPermissions` threw and nothing caught it. The drop
  goes on without the drag's permissions. A drop with a document that
  cannot be opened or copied now brings the other documents and is
  marked truncated; before, it brought no files and was not marked
  ([#449](https://github.com/Rawframe-Project/maul-window/pull/449)).
- **Breaking:** on Android, a dropped or chosen document whose
  provider sends nothing for five seconds is left out, and the drop or
  the dialog's answer is marked truncated; before, the copy waited for
  it without end. The five seconds start again with each piece the
  provider sends. Destroying the window now stops a drop's or a
  dialog's copy
  ([#457](https://github.com/Rawframe-Project/maul-window/pull/457)).
- **Breaking:** on iOS, a drop with an item it does not deliver is
  now marked truncated: an item that is neither a file nor text, that
  failed to load, or whose file could not be copied. A text item that
  fails to load is left out rather than given as an empty text
  ([#454](https://github.com/Rawframe-Project/maul-window/pull/454)).

## [0.11.0](https://github.com/Rawframe-Project/maul-window/compare/v0.10.0...v0.11.0) (2026-11-04)

### Changed

- **Breaking:** on Windows, a generic HID gamepad gets its controls from
  the first 32 capabilities its descriptor gives of the Button page and
  the first 32 of the Generic Desktop page, whatever other pages it
  has. Before, a pad with more than 32 button capabilities got no
  buttons, and one with more than 32 value capabilities got no axes and
  no hats. Capabilities of other pages, such as a vendor's, counted
  toward the 32, so a descriptor that gave more than 32 of them ahead
  of its controls got none either. A pad left with no controls of
  either kind was not added as a gamepad
  ([#441](https://github.com/Rawframe-Project/maul-window/pull/441),
  [#443](https://github.com/Rawframe-Project/maul-window/pull/443)).
- Maul Window builds against Maul Unicode 1.0.0, which has the API and
  the results of 0.13.0, so nothing a program gets from Maul Window
  changes. The installed CMake config and pkg-config file ask for
  Maul Unicode 1.0.0, and a build on a machine with only Maul Unicode
  0.13 installed fetches 1.0.0 instead of using it
  ([#439](https://github.com/Rawframe-Project/maul-window/pull/439)).

## [0.10.0](https://github.com/Rawframe-Project/maul-window/compare/v0.9.0...v0.10.0) (2026-11-04)

### Changed

- **Breaking:** on Wayland, a drag that enters while a drop is still
  being read from the dragging program is refused, accepted as no type,
  and brings no records. Before, it brought `mwin_eventDragEntered` and
  its moves, the source was told the window would take it, and its drop
  brought `mwin_eventDragLeft` instead of `mwin_eventDropped`, since the
  reads belonged to the drop before it. The drop being read is
  delivered as before
  ([#428](https://github.com/Rawframe-Project/maul-window/pull/428)).
- **Breaking:** on X11 and Wayland, a compose sequence that types 64
  bytes or more types its text when it fits the window's text room
  (`textBytesPerWindow`), and posts `mwin_eventInputStateReset` after
  its key past it. Before, it typed nothing, with no reset. On X11, a key
  held for IBus's or Fcitx's answer keeps such a text in order behind
  the keys before it, and a key whose text was lost goes through the
  input method too, its reset posted after it
  ([#430](https://github.com/Rawframe-Project/maul-window/pull/430)).

## [0.9.0](https://github.com/Rawframe-Project/maul-window/compare/v0.8.1...v0.9.0) (2026-11-03)

### Changed

- **Breaking:** on X11, each clipboard or primary selection read uses a
  property of its own, the next of four, and takes only an answer that
  names its selection, target and property, or no property, and pieces
  only in that property. Before, a read took any answer sent to its
  window, so a late answer to a read that ran out of time answered the
  next read with the earlier read's data. An answer for another read is
  now left: the read waits for its own or fails after five seconds. A
  read that ran out of time or stopped taking pieces rests its property
  for a minute, and with all four resting a read fails at once
  ([#423](https://github.com/Rawframe-Project/maul-window/pull/423)).
- **Breaking:** on X11, each conversion of a drop goes into a property
  of its own, the next of four, and takes only an answer to the drop's
  window that names its target and property, or no property. Before,
  any answer while a drop ran was taken, so a late answer to an earlier
  drop delivered that drop's files or text with the next one. Another
  answer is now left: the drop waits for its own or is delivered
  truncated after five seconds. A drop that ran out of time, or whose
  answer came in pieces, rests its property for a minute, and with all
  four resting a drop is delivered at once with no files, no text and
  `truncated` set
  ([#426](https://github.com/Rawframe-Project/maul-window/pull/426)).

## [0.8.1](https://github.com/Rawframe-Project/maul-window/compare/v0.8.0...v0.8.1) (2026-11-03)

### Fixed

- On X11, a commit or a composition from IBus or Fcitx is now held up to
  the `textBytesPerWindow` limit. A commit past it posts
  `mwin_eventInputStateReset`; before, one past 1024 bytes was dropped
  with no reset. A composition past it posts the reset, then ends;
  before, one past 512 bytes ended without the reset
  ([#410](https://github.com/Rawframe-Project/maul-window/pull/410)).
- On Windows, a UTF-16 index the input method gives inside a surrogate
  pair, for a composition's caret, selection or clause, now ends before
  the pair, as on the other platforms; it fell after the pair. A
  composition string whose second read returns an error, no size or
  more than the first read said is refused; an error could have been
  taken as a count of about two billion units and read past the buffer
  ([#412](https://github.com/Rawframe-Project/maul-window/pull/412)).
- On the web with Emscripten, text another script pushes, a dropped
  file's name, the page's languages and a typed key's character turn
  each lone surrogate into U+FFFD, as text field strings and gamepad
  names do since 0.8.0; before, such a commit or file name was lost and
  the language list not taken. On the web, a page canvas whose id holds
  a lone surrogate, which no CSS selector can name, is refused: the
  window's creation answers `mwin_outcomeFailed`
  ([#413](https://github.com/Rawframe-Project/maul-window/pull/413)).
- On Windows, a HID gamepad whose input report does not fit a
  1024-byte raw input read is turned away; before, it was added and
  never moved, since none of its reports could be read
  ([#417](https://github.com/Rawframe-Project/maul-window/pull/417)).

## [0.8.0](https://github.com/Rawframe-Project/maul-window/compare/v0.7.0...v0.8.0) (2026-11-03)

The iOS device check, that a window shows no flash against the launch
screen before its first frame, is waived by the owner for this
release, which ships on the iOS simulator suite: its iOS changes leave
the launch and the first frame alone.

### Changed

- **Breaking:** Maul Window needs Maul Unicode 0.13.0. A build that
  provides Maul Unicode itself must provide 0.13.0. On macOS, iOS,
  Android and the web, a UTF-16 index an input method gives inside a
  surrogate pair, for a caret, a selection or a clause, now ends before
  the pair; on macOS and iOS it fell after the pair, on Android a
  selection's end did, and so did a caret on the web with Emscripten
  ([#334](https://github.com/Rawframe-Project/maul-window/pull/334),
  [#399](https://github.com/Rawframe-Project/maul-window/pull/399),
  [#408](https://github.com/Rawframe-Project/maul-window/pull/408)).
- **Breaking:** names settled for 1.0
  ([#384](https://github.com/Rawframe-Project/maul-window/pull/384),
  [#386](https://github.com/Rawframe-Project/maul-window/pull/386),
  [#387](https://github.com/Rawframe-Project/maul-window/pull/387),
  [#392](https://github.com/Rawframe-Project/maul-window/pull/392)):

  | 0.7.0 | 0.8.0 |
  |---|---|
  | `mwinEvent.type`, `mwinEventType` | `mwinEvent.kind`, `mwinEventKind` |
  | `mwinGamepad_GetMotion` | `mwinGamepad_TakeMotion` |
  | `mwinContext_HoldTestRequests` | `mwinContext_EnableTestHold`, read back with the new `mwinContext_IsTestHoldEnabled` |
  | `mwinContext_GetDroppedFiles`, `mwinContext_GetDroppedText` | `mwinDrop_GetFiles`, `mwinDrop_GetText` |
  | a drop's `uint32_t` number (`mwinDropEvent.drop`) | an `mwinDropId` |

  The event kinds keep their names and numbers. A drop id answers
  `mwin_errorStale` for the null id, another slot's id and a drop a
  later one replaced, as the number did.
- **Breaking:** `mwinWindow_RequestTextInput` takes no caret;
  `mwinWindow_RequestTextInputCaret` sets it, as its own request kind
  (`mwin_requestTextInputCaret`), so a newer caret supersedes an older
  one and never a text input request. A window keeps its caret while
  text input is off and on again. On Wayland, moving the caret no
  longer sends text-input-v3's `enable` again, which reset the input
  method's state on every move
  ([#393](https://github.com/Rawframe-Project/maul-window/pull/393)).
- **Breaking:** text lengths and composition offsets are `size_t`:
  `mwinTextEvent.length`, `mwinPreeditEvent.length`, `selectionStart`
  and `selectionEnd`, `mwinPreeditSegment.start` and `length`, and the
  web handles' `selectorLength` and `accessibilityLength`.
  `mwinPreeditEvent.caret` is `ptrdiff_t` and keeps -1 for a hidden
  caret ([#388](https://github.com/Rawframe-Project/maul-window/pull/388)).
- **Breaking:** `mwinRequest_GetDialogFiles` and
  `mwinContext_GetTestIcon` report their count in a `size_t*`, as the
  listing calls do
  ([#394](https://github.com/Rawframe-Project/maul-window/pull/394)).
- **Breaking:** `mwinPointerEvent.buttons` is an `mwinMouseButtons`
  (`uint32_t`, a named bit for each button, `mwin_mouseLeft` to
  `mwin_mouseForward`), `mwinGamepadState.buttons` an
  `mwinGamepadButtons` (`uint32_t`), and `mwinPenEvent.button` an
  `mwinPenButton` (`int32_t`, `mwin_penButtonNone` and
  `mwin_penButtonBarrel`). The pointer and pen records' layouts change
  ([#389](https://github.com/Rawframe-Project/maul-window/pull/389)).
- **Breaking:** the kinds, modes and choices of the public structs and
  calls are `int32_t`, and the sets of bit flags (`mwinModifiers`,
  `mwinWindowStyle`, `mwinPenFlags`, `mwinDragContents`,
  `mwinGamepadCapabilities`) are `uint32_t`. This changes the layout of
  the event, info and def structs. A negative kind is refused with
  `mwin_errorInvalid`, and counted as a misuse on a context; a cursor
  mode, window mode, window kind, dialog kind, hit region's kind,
  message box's kind or buttons, or test answer of `INT32_MIN` used to
  become 0 and go ahead. `mwinGamepad_SetTestButton` and
  `mwinGamepad_SetTestAxis` answer `mwin_errorInvalid` for a value
  below 0 or past 255
  ([#315](https://github.com/Rawframe-Project/maul-window/pull/315)).
- **Breaking:** four counts are named by the family's `thingCount` rule
  ([#315](https://github.com/Rawframe-Project/maul-window/pull/315)):

  | 0.7.0 | 0.8.0 |
  |---|---|
  | `mwinPointerEvent.clicks` | `mwinPointerEvent.clickCount` |
  | `mwinEvent.samples` | `mwinEvent.sampleCount` |
  | `mwinGamepadInfo.rawButtons` | `mwinGamepadInfo.rawButtonCount` |
  | `mwinGamepadInfo.rawAxes` | `mwinGamepadInfo.rawAxisCount` |

- **Breaking:** a getter that fills a caller's buffer or list leaves the
  bytes or ids past those it reports as they were when it succeeds; it
  used to zero them. A failure still zeroes the whole capacity. This
  covers `mwinRequest_GetClipboardText`, `GetClipboardData`,
  `GetPrimaryText` and `GetDialogFiles`; `mwinDrop_GetFiles` and
  `mwinDrop_GetText`; `mwinContext_GetKeyboardLayout`,
  `GetPreferredLocales`, `GetGamepads` and `GetMonitors`; and the test
  platform's `mwinWindow_GetTestTitle`, `mwinContext_GetTestClipboard`,
  `GetTestClipboardData`, `GetTestPrimary`, `GetTestOpened` and
  `GetTestDialog`. Text is never NUL-terminated, so a program reads
  only the length the call reports
  ([#313](https://github.com/Rawframe-Project/maul-window/pull/313)).
- **Breaking:** `mwinContext_NextEvent` and `mwinGamepad_TakeMotion`,
  refused with `mwin_errorBusy` because they were called from inside
  the context's allocator while another call uses the context, leave
  their output as it was; they used to zero it. The id of what a call
  makes (a window, a cursor, a request) is still the null id on every
  failure
  ([#290](https://github.com/Rawframe-Project/maul-window/pull/290)).
- Control characters never reach text or compositions. A committed tab
  arrives as Tab's press and release, and a line feed, a carriage
  return, or a carriage return followed by a line feed in the same
  commit as one Enter, with the text around them as text records, in
  order. Every other
  control character (C0, DEL, C1) is dropped from text and
  compositions, and a composition's caret, selection and segments move
  with the bytes that go. Before, the web, Wayland, IBus, Fcitx and the
  Win32 input method passed them on, NUL included, and Android and iOS
  took a carriage return and line feed as two Enters
  ([#339](https://github.com/Rawframe-Project/maul-window/pull/339),
  [#343](https://github.com/Rawframe-Project/maul-window/pull/343)).
- The preferred locales keep the longest beginning of the user's list
  that fits the `localeBytes` limit on every platform: the first tag
  that does not fit is left out with every tag after it, and a list
  whose first tag does not fit is empty. Windows hands over its list
  only whole, so there a list that does not fit keeps only its first
  language, the one Windows shows, where that fits. Before, Android,
  the web and Windows left a list past the limit as it was, or empty,
  without `mwin_eventLocaleChanged`. Linux held at most 256 bytes of
  tags whatever the limit, and let a later, shorter tag in after one
  that did not fit. When a desktop source named languages none of
  which fit, it took AccountsService's `Language` or the starting list
  instead; on Windows, a first language one byte past the limit kept
  the old list
  ([#366](https://github.com/Rawframe-Project/maul-window/pull/366),
  [#368](https://github.com/Rawframe-Project/maul-window/pull/368),
  [#370](https://github.com/Rawframe-Project/maul-window/pull/370),
  [#402](https://github.com/Rawframe-Project/maul-window/pull/402)).
- **Test platform:** `mwinContext_SetTestLocales` takes a list past the
  `localeBytes` limit as a platform's list, keeping its leading tags
  that fit; it answered `mwin_errorCapacity`
  ([#366](https://github.com/Rawframe-Project/maul-window/pull/366)).

### Added

- `mwinInitFunction`, `mwinFrameFunction` and `mwinQuitFunction` type
  `mwinAppDef`'s `init`, `frame` and `quit`, so a program can declare
  them; the def's layout is unchanged. `mwinShowMessageBox` says that a
  failure leaves `acceptedOut` as it was
  ([#385](https://github.com/Rawframe-Project/maul-window/pull/385)).

### Fixed

- **Android:** the on-screen keyboard showed by itself over a window
  that never asked for it, whenever the window gained the focus. In
  landscape it covered the window's middle, so touches meant for the
  program typed letters instead. It now shows only when the program
  asks for it
  ([#327](https://github.com/Rawframe-Project/maul-window/pull/327)).
- **Android:** asking for the on-screen keyboard, or for it with another
  purpose, while an input method composed (a hardware keyboard composes
  through it while the window accepts text) threw the composition away,
  and the program was not told it ended. The composition is now
  committed; only stopping text input drops it
  ([#330](https://github.com/Rawframe-Project/maul-window/pull/330)).
- **Android:** a document whose provider gave a name starting with
  U+0000 was lost, since its copy's file name was empty; a U+0000 later
  in the name cut it short. Each U+0000 now becomes `_`, as each `/`
  does
  ([#341](https://github.com/Rawframe-Project/maul-window/pull/341)).
- **Android:** a document name of a million UTF-16 units held the main
  thread for minutes while it was cut to 255 bytes, and a cut that
  ended at a lone low surrogate dropped one character too many
  ([#362](https://github.com/Rawframe-Project/maul-window/pull/362)).
- **Linux:** a file dialog run through zenity could hand the program
  other paths than the one chosen: a name ending in a line feed lost
  it, and a single choice was split at every byte 0x1E, so a path
  holding one came back as two files. A dialog whose only path went
  past the limits now answers `mwin_outcomeTooLarge`, on every backend,
  as the header says; it answered `mwin_outcomeFailed`
  ([#346](https://github.com/Rawframe-Project/maul-window/pull/346)).
- **Linux:** power, settings, file dialogs and input methods took their
  D-Bus signals from any program on the bus. Another local program
  could set `onBattery`, choose a portal dialog's files, change
  settings, or type text into the focused window. Each now hears only
  the service's owner
  ([#347](https://github.com/Rawframe-Project/maul-window/pull/347)).
- **Windows:** a drop read a medium the dragging program handed over in
  another form, such as a stream, as if it were global memory, and
  read a file list past `droppedFiles` at a cost growing with the
  square of its paths. A medium of another kind is now let go unread
  and the drop marked truncated
  ([#351](https://github.com/Rawframe-Project/maul-window/pull/351)).
- **Windows:** a drop lost its files or text when the data object
  answered with a success code other than `S_OK`, a path left out took
  a file's place, and a file list whose header pointed past its memory
  delivered nothing without marking the drop truncated. The file list
  is now read once, past paths left out, and checked against its
  memory
  ([#356](https://github.com/Rawframe-Project/maul-window/pull/356)).
- **Windows:** gamepad names were cut short or thrown away: a
  Windows.Gaming.Input name lost everything past its 21st character
  ("Xbox Wireless Control"), and a HID name of 22 or more characters
  of most non-Latin scripts became "HID gamepad". Names are now cut to
  whole characters within 64 bytes
  ([#364](https://github.com/Rawframe-Project/maul-window/pull/364)).
- **macOS and iOS:** clipboard and drop text was cut at a U+0000, and
  text with a lone surrogate was left out of a macOS drop, failed a
  clipboard read, and crashed the program in an iOS drop. Text is now
  taken by its UTF-16 units, U+0000 kept and a lone surrogate as U+FFFD
  ([#353](https://github.com/Rawframe-Project/maul-window/pull/353)).
- **iOS and macOS:** typed text with a lone surrogate was lost without
  a sign, and a composition with one was not shown; a U+0000 cut a
  composition short. Typed and composed text is now taken by its UTF-16
  units, and a reset is posted when there is no memory for it. A macOS
  drop now marks itself truncated when it leaves out a file whose path
  is not UTF-8, and a macOS or iOS file dialog fails a choice it cannot
  convert, instead of answering with fewer files
  ([#358](https://github.com/Rawframe-Project/maul-window/pull/358),
  [#360](https://github.com/Rawframe-Project/maul-window/pull/360)).
- **Web:** with Emscripten, typed or composed text holding a lone
  surrogate, which another script on the page, an input method or a
  device's name can give, was lost without a reset, and a gamepad's
  name was cut short at it. Each lone surrogate is now U+FFFD, as on
  every other platform and in the wasm32-wasi build
  ([#408](https://github.com/Rawframe-Project/maul-window/pull/408)).
- **X11:** a button event for button 0, which another program on the
  display can send, posted a press of no button that never ended. It is
  now ignored
  ([#395](https://github.com/Rawframe-Project/maul-window/pull/395)).
- A free function could read a block it had just freed. When a new
  payload replaced an old one (a clipboard read's text, data or primary
  text, a file dialog's files, a drop's files and text), the old block
  went to the allocator's free function while the getters still read
  it, and a getter called from there read freed memory. The replaced
  request or drop is now stale before its block goes back, so such a
  getter answers `mwin_errorStale`
  ([#303](https://github.com/Rawframe-Project/maul-window/pull/303)).
- While `mwinDestroyWindow` gave the window's blocks to the allocator's
  free function, `mwinWindow_GetState` and `mwinWindow_GetNativeHandles`
  called from there still answered for the window, and a cursor was
  still found while `mwinDestroyCursor` freed its images. The window's
  id is now stale before its blocks reach the free function, and the
  cursor's before its images do
  ([#309](https://github.com/Rawframe-Project/maul-window/pull/309)).
- After `quit`, the context's teardown gave its blocks to the
  allocator's free function while its windows, cursors and payloads
  were still found and the platform could still be reached; a call from
  there could read a freed block. Once `quit` returns, every window,
  cursor, request and drop id is stale there,
  `mwinContext_GetKeyReach` and `mwinContext_GetKeyboardLayout` answer
  `mwin_errorState`, and `mwinContext_MapKeyCode` answers no key
  ([#318](https://github.com/Rawframe-Project/maul-window/pull/318)).
- **Test platform:** `mwinWindow_GetTestTextInput` and
  `mwinWindow_GetTestVirtualKeyboard` left their outputs as they were
  when they failed; they clear them now
  ([#283](https://github.com/Rawframe-Project/maul-window/pull/283)).
- **Build:** a version bump did not reach an existing build directory.
  CMake did not configure again, so the build kept the old version in
  its package version file, its pkg-config file and its ABI version
  ([#324](https://github.com/Rawframe-Project/maul-window/pull/324)).

## [0.7.0](https://github.com/Rawframe-Project/maul-window/compare/v0.6.0...v0.7.0) (2026-10-29)

### Changed

- **Breaking:** Maul Window needs Maul Unicode 0.8.0. A build that
  provides Maul Unicode itself must provide 0.8.0
  ([#273](https://github.com/Rawframe-Project/maul-window/pull/273)).
- **Breaking:** the public functions are named by the Maul family's
  naming rule, with no aliases. A call on one object is
  `mwinObject_Verb...`, the object being the kind of its first id
  (`mwinWindow_RequestTitle`, `mwinGamepad_GetState`,
  `mwinRequest_GetClipboardText`); a call that takes no id acts on the
  context (`mwinContext_NextEvent`). Creation, destruction, defaults and
  calls on no object keep `mwinVerbNoun`, and the test platform's calls
  put `Test` after the verb. Their parameters and behavior are
  unchanged: code that calls them changes the names and nothing else
  ([#264](https://github.com/Rawframe-Project/maul-window/pull/264)).

  | 0.6.0 | 0.7.0 |
  |---|---|
  | `mwinTestAddGamepad` | `mwinAddTestGamepad` |
  | `mwinTestAddMonitor` | `mwinAddTestMonitor` |
  | `mwinGetDroppedFiles` | `mwinContext_GetDroppedFiles` |
  | `mwinGetDroppedText` | `mwinContext_GetDroppedText` |
  | `mwinGetGamepads` | `mwinContext_GetGamepads` |
  | `mwinGetKeyReach` | `mwinContext_GetKeyReach` |
  | `mwinGetKeyboardLayout` | `mwinContext_GetKeyboardLayout` |
  | `mwinGetContextMisuse` | `mwinContext_GetMisuse` |
  | `mwinGetMonitors` | `mwinContext_GetMonitors` |
  | `mwinGetPreferredLocales` | `mwinContext_GetPreferredLocales` |
  | `mwinGetSystemFacts` | `mwinContext_GetSystemFacts` |
  | `mwinTestGetClipboard` | `mwinContext_GetTestClipboard` |
  | `mwinTestGetClipboardData` | `mwinContext_GetTestClipboardData` |
  | `mwinTestGetDialog` | `mwinContext_GetTestDialog` |
  | `mwinTestGetIcon` | `mwinContext_GetTestIcon` |
  | `mwinTestGetOpened` | `mwinContext_GetTestOpened` |
  | `mwinTestGetPrimary` | `mwinContext_GetTestPrimary` |
  | `mwinTestHold` | `mwinContext_HoldTestRequests` |
  | `mwinMapKeyCode` | `mwinContext_MapKeyCode` |
  | `mwinNextEvent` | `mwinContext_NextEvent` |
  | `mwinTestPost` | `mwinContext_PostTestEvent` |
  | `mwinTestSetAnswer` | `mwinContext_SetTestAnswer` |
  | `mwinTestSetClipboard` | `mwinContext_SetTestClipboard` |
  | `mwinTestSetClipboardData` | `mwinContext_SetTestClipboardData` |
  | `mwinTestSetClipboardUtf16` | `mwinContext_SetTestClipboardUtf16` |
  | `mwinTestSetDialogFiles` | `mwinContext_SetTestDialogFiles` |
  | `mwinTestSetKeyReach` | `mwinContext_SetTestKeyReach` |
  | `mwinTestSetLocales` | `mwinContext_SetTestLocales` |
  | `mwinTestSetPrimary` | `mwinContext_SetTestPrimary` |
  | `mwinTestSetScale` | `mwinContext_SetTestScale` |
  | `mwinTestSetSystemFacts` | `mwinContext_SetTestSystemFacts` |
  | `mwinTestSetTime` | `mwinContext_SetTestTime` |
  | `mwinSetGamepadMotion` | `mwinGamepad_EnableMotion` |
  | `mwinGetGamepadInfo` | `mwinGamepad_GetInfo` |
  | `mwinGetGamepadMotion` | `mwinGamepad_GetMotion` |
  | `mwinGetGamepadState` | `mwinGamepad_GetState` |
  | `mwinTestGetRumble` | `mwinGamepad_GetTestRumble` |
  | `mwinTestGetTriggerRumble` | `mwinGamepad_GetTestTriggerRumble` |
  | `mwinTestGetMotionOn` | `mwinGamepad_IsTestMotionEnabled` |
  | `mwinTestGamepadMotion` | `mwinGamepad_PostTestMotion` |
  | `mwinSetGamepadRumble` | `mwinGamepad_SetRumble` |
  | `mwinTestGamepadAxis` | `mwinGamepad_SetTestAxis` |
  | `mwinTestGamepadButton` | `mwinGamepad_SetTestButton` |
  | `mwinTestChangeGamepad` | `mwinGamepad_SetTestInfo` |
  | `mwinSetGamepadTriggerRumble` | `mwinGamepad_SetTriggerRumble` |
  | `mwinResultName` | `mwinGetResultName` |
  | `mwinGetMonitorInfo` | `mwinMonitor_GetInfo` |
  | `mwinTestChangeMonitor` | `mwinMonitor_SetTestInfo` |
  | `mwinTestRemoveGamepad` | `mwinRemoveTestGamepad` |
  | `mwinTestRemoveMonitor` | `mwinRemoveTestMonitor` |
  | `mwinGetClipboardData` | `mwinRequest_GetClipboardData` |
  | `mwinGetClipboardText` | `mwinRequest_GetClipboardText` |
  | `mwinGetDialogFiles` | `mwinRequest_GetDialogFiles` |
  | `mwinGetPrimaryText` | `mwinRequest_GetPrimaryText` |
  | `mwinTestAskAccessibility` | `mwinWindow_AskTestAccessibility` |
  | `mwinGetNativeHandles` | `mwinWindow_GetNativeHandles` |
  | `mwinGetWindowState` | `mwinWindow_GetState` |
  | `mwinTestGetCursor` | `mwinWindow_GetTestCursor` |
  | `mwinTestGetTextInput` | `mwinWindow_GetTestTextInput` |
  | `mwinTestGetTitle` | `mwinWindow_GetTestTitle` |
  | `mwinTestGetVirtualKeyboard` | `mwinWindow_GetTestVirtualKeyboard` |
  | `mwinTestDrop` | `mwinWindow_PostTestDrop` |
  | `mwinRequestAccessibilityRoot` | `mwinWindow_RequestAccessibilityRoot` |
  | `mwinRequestAspectRatio` | `mwinWindow_RequestAspectRatio` |
  | `mwinRequestClipboardRead` | `mwinWindow_RequestClipboardRead` |
  | `mwinRequestClipboardReadData` | `mwinWindow_RequestClipboardReadData` |
  | `mwinRequestClipboardWrite` | `mwinWindow_RequestClipboardWrite` |
  | `mwinRequestClipboardWriteData` | `mwinWindow_RequestClipboardWriteData` |
  | `mwinRequestCursorImage` | `mwinWindow_RequestCursorImage` |
  | `mwinRequestCursorMode` | `mwinWindow_RequestCursorMode` |
  | `mwinRequestCursorShape` | `mwinWindow_RequestCursorShape` |
  | `mwinRequestFileDialog` | `mwinWindow_RequestFileDialog` |
  | `mwinRequestFocus` | `mwinWindow_RequestFocus` |
  | `mwinRequestHitRegions` | `mwinWindow_RequestHitRegions` |
  | `mwinRequestIcon` | `mwinWindow_RequestIcon` |
  | `mwinRequestKeepAwake` | `mwinWindow_RequestKeepAwake` |
  | `mwinRequestMode` | `mwinWindow_RequestMode` |
  | `mwinRequestOpacity` | `mwinWindow_RequestOpacity` |
  | `mwinRequestOpenUrl` | `mwinWindow_RequestOpenUrl` |
  | `mwinRequestPosition` | `mwinWindow_RequestPosition` |
  | `mwinRequestPrimaryRead` | `mwinWindow_RequestPrimaryRead` |
  | `mwinRequestPrimaryWrite` | `mwinWindow_RequestPrimaryWrite` |
  | `mwinRequestRevealFile` | `mwinWindow_RequestRevealFile` |
  | `mwinRequestSize` | `mwinWindow_RequestSize` |
  | `mwinRequestSizeLimits` | `mwinWindow_RequestSizeLimits` |
  | `mwinRequestStyle` | `mwinWindow_RequestStyle` |
  | `mwinRequestTextInput` | `mwinWindow_RequestTextInput` |
  | `mwinRequestTitle` | `mwinWindow_RequestTitle` |
  | `mwinRequestVirtualKeyboard` | `mwinWindow_RequestVirtualKeyboard` |
  | `mwinRequestVisible` | `mwinWindow_RequestVisible` |

- **Breaking:** a call on the context that fails leaves no value from
  before in its outputs: a value is zero, an id the null id and a
  request the null request, whether the call was refused, named an
  object that is gone, or was made from inside the context's allocator.
  Each out-parameter's documentation says what a failure leaves
  ([#269](https://github.com/Rawframe-Project/maul-window/pull/269)).
- **Breaking:** the fourteen calls that copy text or bytes out
  (`mwinRequest_GetClipboardText`, `mwinContext_GetDroppedFiles`,
  `mwinContext_GetKeyboardLayout`, `mwinContext_GetPreferredLocales`
  and the others) write nothing into a buffer too short: they answer
  `mwin_errorCapacity` with the length needed, and
  `mwinRequest_GetDialogFiles` also with the number of paths, and leave
  the buffer zeroed. They used to copy the part that fit, which could
  end inside a character or a path. A program that read that part must
  ask again with a buffer of the length given
  ([#269](https://github.com/Rawframe-Project/maul-window/pull/269)).
- **Breaking:** `mwinContext_GetGamepads` and `mwinContext_GetMonitors`
  answer `mwin_success` when the ids do not all fit, with the first
  ones written and the total in `countOut`. They answered
  `mwin_errorCapacity`; a program that tested for it compares the count
  with its capacity instead
  ([#269](https://github.com/Rawframe-Project/maul-window/pull/269)).

### Added

- `mwinGamepad_IsMotionEnabled` tells whether a gamepad's motion
  sensors are on
  ([#264](https://github.com/Rawframe-Project/maul-window/pull/264)).
- A program that builds Maul Unicode itself can read the version Maul
  Window is built and tested with, at configure time:
  `maul-window_UNICODE_VERSION` from the installed package, set even
  when the program's Maul Unicode is another version, and the cache
  variable `MAUL_WINDOW_UNICODE_VERSION` when Maul Window is built from
  source with `add_subdirectory` or FetchContent
  ([#277](https://github.com/Rawframe-Project/maul-window/pull/277)).

### Fixed

- **Android:** a mouse move could be lost. Android 11 can end a
  mouse's hovering between two of its moves and send the second as a
  hover enter, which posted nothing while the cursor was inside; it
  now moves the cursor
  ([#271](https://github.com/Rawframe-Project/maul-window/pull/271)).
- **Android:** after an activity started turned, the monitor could say
  for up to two seconds that the display was turned the other way and
  narrower than the window on it (Android 11). While the window does
  not fit in the display as last read, the display is read again every
  tenth of a second
  ([#275](https://github.com/Rawframe-Project/maul-window/pull/275)).

## [0.6.0](https://github.com/Rawframe-Project/maul-window/compare/v0.5.1...v0.6.0) (2026-10-29)

The device checks on real hardware are waived by the owner for releases
through 2026-10-29, so 0.6.0 ships on its other gates. The iOS check,
that a window shows no flash against the launch screen before its first
frame, runs against it in
[#254](https://github.com/Rawframe-Project/maul-window/issues/254).

### Changed

- **Breaking:** Maul Window needs Maul Unicode 0.6.0, against which
  its Android, web and Windows backends did not build. A build that
  provides Maul Unicode itself must provide 0.6.0
  ([#250](https://github.com/Rawframe-Project/maul-window/pull/250)).
- **Breaking:** an argument past a fixed bound with a named constant is
  refused with the new `mwin_errorLimit` (-9) instead of
  `mwin_errorInvalid`, and counts one misuse. The bound is checked on
  lengths and counts before any content is read. `mwinCreateWindow`
  refuses a def whose title passes the `titleBytes` limit with
  `mwin_errorCapacity`, as `mwinRequestTitle` already did. A program
  that tests for `mwin_errorInvalid` on these refusals must test for
  the new results
  ([#182](https://github.com/Rawframe-Project/maul-window/pull/182)).
- **Breaking:** the fourteen bounds refused with `mwin_errorLimit` are
  renamed with the prefix `MWIN_MAX_`, with their values unchanged and
  no aliases: `MWIN_ADDRESS_BYTES`, `MWIN_CANVAS_SELECTOR_BYTES`,
  `MWIN_CLIPBOARD_ITEMS`, `MWIN_CLIPBOARD_MIME`, `MWIN_CURSOR_IMAGES`,
  `MWIN_CURSOR_SIZE`, `MWIN_DIALOG_FILTER_BYTES`,
  `MWIN_DIALOG_FILTERS`, `MWIN_DIALOG_TITLE_BYTES`,
  `MWIN_HIT_REGIONS`, `MWIN_ICON_IMAGES`, `MWIN_ICON_SIZE`,
  `MWIN_MESSAGE_BYTES` and `MWIN_MESSAGE_TITLE_BYTES` are now
  `MWIN_MAX_ADDRESS_BYTES` and so on
  ([#186](https://github.com/Rawframe-Project/maul-window/pull/186)).
- **Breaking:** a call on a context from inside that context's
  allocator, which `mwinRequestClipboardWrite`, `mwinRequestIcon` and
  `mwinRequestFileDialog` run partway through, is refused with the new
  `mwin_errorBusy` (-10) and counts one misuse. Every public function
  that takes a non-const context refuses it. Such a call used to go
  ahead, and could destroy the window, take a request slot or drain the
  queue while the outer call was still using them
  ([#198](https://github.com/Rawframe-Project/maul-window/pull/198)).

### Added

- `MWIN_INPUT_PURPOSES` counts the input purposes: every purpose is
  below it. `mwinRequestVirtualKeyboard` refuses a purpose from it on
  ([#228](https://github.com/Rawframe-Project/maul-window/pull/228)).

### Fixed

- A window's `mwin_eventInputStateReset` ends its composition:
  `composing` goes false, and the input method's next preedit starts
  one again. After a composition that did not fit the window's text
  storage, or one lost to full storage, the program used to keep
  drawing the old one, and the
  character keys that went down were left out as a composition's keys
  until a later preedit
  ([#194](https://github.com/Rawframe-Project/maul-window/pull/194)).
- After such a reset, the character keys the input method still takes
  for its composition stay left out, and the program reads the input
  method's empty preedit when its composition ends. They used to reach
  the program as presses and releases until the input method's next
  preedit
  ([#199](https://github.com/Rawframe-Project/maul-window/pull/199)).
- On Wayland, the input method's committed and composed text that is
  not UTF-8 is repaired with U+FFFD. Committed text
  used to be lost without a trace, and such a composition dropped,
  leaving the previous one showing
  ([#188](https://github.com/Rawframe-Project/maul-window/pull/188)).
- On iOS, a window takes touches before it first draws: it is black
  from its creation. Its touches used to go to the home screen behind
  it until its first frame was presented, and always in a simulator
  without a Metal device
  ([#197](https://github.com/Rawframe-Project/maul-window/pull/197)).
- On Linux, the motion samples of a device that stamps its reports
  (`MSC_TIMESTAMP`) are timed on the records' clock, as
  `mwinGamepadMotion.timeNs` is documented. Their time used to count
  from the device's first stamp
  ([#164](https://github.com/Rawframe-Project/maul-window/pull/164)).
- On Linux, after the kernel drops a device's events, a pad and its
  motion sensors skip what is left of the cut report and read the
  device's state again. A motion axis whose change was lost used to
  keep its old value until it changed again, and a pad posted its state
  mixed with the rest of the cut report
  ([#170](https://github.com/Rawframe-Project/maul-window/pull/170)).
- On Linux, a pad whose buttons cannot be read again after such a drop,
  as when the device has gone, posts nothing for it. Every button it
  held used to be posted as released
  ([#173](https://github.com/Rawframe-Project/maul-window/pull/173)).
- On Linux and on Windows (a HID pad read through Raw Input), a
  gamepad connected while every slot of `limits.gamepads` was taken is
  added once a slot is free. It used to be added only when plugged in
  again
  ([#213](https://github.com/Rawframe-Project/maul-window/pull/213),
  [#208](https://github.com/Rawframe-Project/maul-window/pull/208)).
- On Android 12 and later, each of a gamepad's two motors runs at its
  own strength. Both used to run at the strength of one of them.
  Android 11's single vibrator still runs at the stronger of the two
  ([#224](https://github.com/Rawframe-Project/maul-window/pull/224)).
- On Android, a gamepad whose motion sensors Android finds a moment
  after adding it gains motion, told by `mwin_eventGamepadChanged`. It
  used to never offer motion, and `mwinSetGamepadMotion` answered
  unsupported
  ([#225](https://github.com/Rawframe-Project/maul-window/pull/225)).
- On Android 11, a gamepad Android first read half merged is found: the
  library reads a new device half a second after it is first listed,
  and a pad still read part way is added at its first input, with
  Android's standard gamepad axes. Such a pad used to stay invisible to
  the program for as long as it ran
  ([#227](https://github.com/Rawframe-Project/maul-window/pull/227)).
- On Android, a stop of a gamepad's rumble, asked for or made as the
  context ends, stops the motors. After Android changed the device, as
  when it found a pad's motion sensors, the stop used to return
  `mwin_success` and leave the motors running until the time first
  asked for ran out
  ([#240](https://github.com/Rawframe-Project/maul-window/pull/240)).

## [0.5.1](https://github.com/Rawframe-Project/maul-window/compare/v0.5.0...v0.5.1) (2026-10-27)

### Fixed

- On X11 and Wayland, a drag over a window the program destroys ends
  with the window: none of its records reach the window that takes its
  place, and a drop still being gathered for it is refused to its
  source instead of being delivered to that window
  ([#154](https://github.com/Rawframe-Project/maul-window/pull/154)).
- On X11 and Wayland, a drag still reported when another enters is
  reported left first, so a window no longer hears two
  `mwin_eventDragEntered` without a leave between them, as when an X11
  source ended without a leave or another program started a drag
  ([#156](https://github.com/Rawframe-Project/maul-window/pull/156)).
- A gamepad's logical ranges are computed in 64 bits: an axis whose
  device range spans all 32 bits normalizes correctly on Linux, Android
  and Windows, and a Windows HID hat with such a range reads its step
  instead of centred
  ([#159](https://github.com/Rawframe-Project/maul-window/pull/159)).

## [0.5.0](https://github.com/Rawframe-Project/maul-window/releases/tag/v0.5.0) (2026-10-25)

### Changed

- **Breaking:** `mwinMonitorInfo.variableRefresh` is an `mwinTristate`
  (`mwin_yes`, `mwin_no`, or `mwin_unknown` where the platform does not
  tell) instead of a `bool`. A program testing it as a truth value must
  compare it with `mwin_yes`. `mwinTristate` is now declared in
  `base.h`. X11 tells it from `vrr_capable`, macOS 12 and later from
  whether the screen's refresh interval can vary, iOS by a refresh
  above 60 Hz, and Android 16 from `hasArrSupport`. Win32, Wayland, the
  web, older macOS and Android, and an X11 output without
  `vrr_capable` report unknown, where they used to report no
  ([#116](https://github.com/Rawframe-Project/maul-window/pull/116)).

### Added

- On Windows, a window is reported occluded (`mwin_eventOccluded`)
  while it is minimized, cloaked by DWM (as on another virtual
  desktop), while the session is locked or while the display is off,
  and revealed when none of these holds; a dimmed display counts as on.
  `mwinGetWindowState` says the same. Coverage by other windows is not
  reported, since Windows tells it nowhere
  ([#117](https://github.com/Rawframe-Project/maul-window/pull/117)).

### Fixed

- On iOS and Android, a window made where it cannot be seen starts out
  occluded: on iOS one that takes a scene already in the background, on
  Android one made while the activity is stopped and its surface is
  still there (a path the Android emulator does not reach). It used to
  say it
  could be seen until the platform next changed its state
  ([#115](https://github.com/Rawframe-Project/maul-window/pull/115)).

## [0.4.0](https://github.com/Rawframe-Project/maul-window/releases/tag/v0.4.0) (2026-10-25)

### Added

- On iOS, a window is reported occluded (`mwin_eventOccluded`) when
  its scene goes to the background, and revealed
  (`mwin_eventRevealed`) when the scene comes back to the foreground;
  `mwinGetWindowState` says the same. The program hears of it in the
  frame that tells of the suspending, after the suspending record, and
  of the revealing after the resumed record. An inactive scene, under
  Control Center, the app switcher or a system alert, is still seen and
  stays revealed
  ([#110](https://github.com/Rawframe-Project/maul-window/pull/110)).

## [0.3.0](https://github.com/Rawframe-Project/maul-window/releases/tag/v0.3.0) (2026-10-25)

### Added

- On Android, a window is reported occluded (`mwin_eventOccluded`)
  while its activity is stopped, and revealed (`mwin_eventRevealed`)
  when the activity starts again; `mwinGetWindowState` says the same.
  The program hears of it in the frame that tells of the suspending,
  after the suspending record, and of the revealing after the resumed
  record. A pause alone, as under a translucent activity, in split
  screen or in picture-in-picture, leaves the window revealed
  ([#109](https://github.com/Rawframe-Project/maul-window/pull/109)).

## [0.2.0](https://github.com/Rawframe-Project/maul-window/releases/tag/v0.2.0) (2026-10-25)

### Added

- On X11, a window wholly covered by other windows is reported
  occluded (`mwin_eventOccluded`), and revealed (`mwin_eventRevealed`)
  once any part of it can be seen again, as the X server computes it;
  `mwinGetWindowState` says the same. Under a compositing window
  manager the X server reports no window covered, so there a window is
  never occluded. The windows guide now lists when each platform
  reports occlusion
  ([#107](https://github.com/Rawframe-Project/maul-window/pull/107)).

## [0.1.1](https://github.com/Rawframe-Project/maul-window/compare/v0.1.0...v0.1.1) (2026-10-25)

### Fixed

- On Windows, input records (keys, typed text, the mouse, the wheel,
  raw input, touch and pen) carry the time their message happened, as
  `timeNs` promises, instead of the time the library handled it: input
  that waited behind a long frame or a modal loop is no longer stamped
  late by that wait. Touch and pen take the time Windows recorded with
  the sample. Input times never go backwards, across all kinds of input
  ([#102](https://github.com/Rawframe-Project/maul-window/pull/102)).

## [0.1.0](https://github.com/Rawframe-Project/maul-window/releases/tag/v0.1.0) (2026-10-24)

### Changed

- `mwinMessageBoxDef` carries the ABI version, like the application
  def, and `mwinShowMessageBox` refuses a def from other headers with
  `mwin_errorVersion`. A program must rebuild against the new headers
  and build its def with `mwinDefaultMessageBoxDef()`, which now sets
  the version; a def filled in field by field must also set
  `version = MWIN_ABI_VERSION`
  ([#31](https://github.com/Rawframe-Project/maul-window/pull/31)).
- On iOS, a window created when no scene is free completes
  `mwin_outcomeUnsupported` where the application cannot show several
  scenes (an iPhone, or an Info.plist without
  `UIApplicationSupportsMultipleScenes`), instead of
  `mwin_outcomeFailed`
  ([#69](https://github.com/Rawframe-Project/maul-window/pull/69)).

### Added

- iPadOS windows: each further window gets a scene of its own, which
  the system shows side by side or in Stage Manager. Creating one can
  take up to ten seconds, and completes `mwin_outcomeFailed` if the
  system refuses or no scene comes. A scene the user closes asks its
  window to close, and a window the program destroys while others remain
  closes its scene
  ([#69](https://github.com/Rawframe-Project/maul-window/pull/69)).
- A hovering Apple Pencil is reported on iPadOS as pen motion without
  contact, with its tilt on iOS 16.4 and later, as the other platforms
  report a hovering pen
  ([#62](https://github.com/Rawframe-Project/maul-window/pull/62)).
- On Linux the preferred locales follow the desktop while the program
  runs: a language changed in GNOME's settings or in KDE Plasma's
  `plasma-localerc` replaces the list, and `mwin_eventLocaleChanged`
  says so. The list still starts from the program's environment, and
  without a system bus or a configuration folder it simply stays
  ([#67](https://github.com/Rawframe-Project/maul-window/pull/67)).

### Fixed

- On Linux a desktop portal or power service answering with values of
  an unexpected type no longer ends the program, and a text scale that
  is infinite or out of range no longer reaches it
  ([#32](https://github.com/Rawframe-Project/maul-window/pull/32)).
- On X11 a key held for the input method's answer reaches only the
  window it was pressed in, not a new window made in its place
  ([#34](https://github.com/Rawframe-Project/maul-window/pull/34)).
- On the web, records, strings, drops and clipboard text from the page
  are checked and repaired before the program sees them, so another
  script on the page can no longer crash the program or hand it
  positions, pressures, sizes or codes outside the contract
  ([#41](https://github.com/Rawframe-Project/maul-window/pull/41)).
- On Android 11 the on-screen keyboard asked for as an activity starts
  now shows, rather than depending on when input starts on the view
  ([#47](https://github.com/Rawframe-Project/maul-window/pull/47)).
- On Wayland a minimize that supersedes a waiting maximize or
  fullscreen request no longer lets a later configure answer another
  request with that mode's outcome
  ([#56](https://github.com/Rawframe-Project/maul-window/pull/56)).
- On iOS destroying a window whose creation failed no longer crashes,
  and a scene the system closed is never given to the next window
  ([#69](https://github.com/Rawframe-Project/maul-window/pull/69)).

## [0.0.1](https://github.com/Rawframe-Project/maul-window/releases/tag/v0.0.1) (2026-10-23)

The first release: windows, input, gamepads and platform services
behind one contract on Windows, macOS, iOS, Android, Wayland, X11 and
the web, with a headless test backend for programs' own tests.

### Added

- A program model in which every change to a window is a request
  answered by exactly one completion, everything the platform reports
  arrives in one ordered stream, no library thread runs, and all memory
  is taken when the context is created within named limits.
- Windows with their modes, styles, size limits, aspect ratio, opacity
  and icons; owned windows, menus and tooltips; custom chrome with hit
  regions that move and resize through the platform, and Windows 11's
  snap layouts; monitors with their scale, refresh rate, variable
  refresh and HDR facts; the native handles a GPU layer needs, and lost
  and restored surfaces on Android and the web.
- Keys by physical position and by the layout's meaning, which chords
  the platform keeps, text and input method compositions (IBus and
  Fcitx 5 on X11), the on-screen keyboard with an input purpose, mouse,
  wheel, raw motion and pointer capture, system and image cursors,
  touch, and pens with pressure, tilt, eraser and barrel button.
- Gamepads mapped by place through the platform or SDL_GameControllerDB,
  or raw, with batteries, rumble, trigger rumble and motion sensors;
  Windows.Gaming.Input, XInput and HID pads on Windows, evdev on Linux,
  GameController on macOS and iOS, Android's input devices and the
  Gamepad API.
- The clipboard (text, data by MIME type, the primary selection on X11
  and Wayland), drag and drop of files and text, file dialogs, message
  boxes (including one drawn on X11 where neither zenity nor kdialog is
  installed), opening addresses, revealing files and keeping the display
  awake.
- The user's theme, accent, reduced motion, text scale, power source,
  power saving and preferred languages, with change notifications.
- Hooks for accessibility adapters: the platform's root on Windows,
  macOS, iOS and Android (with touch exploration), and a host for ARIA
  elements on the web.
- The web backend with Emscripten, or as plain wasm32-wasi with a
  generated JavaScript module of imports.
- An application def stamped with the version of the headers it was
  built with, which `mwinRun` refuses from another release.
- A headless test backend that plays any platform report and tells what
  a program asked of the platform.
- `java/proguard-rules.pro` for Android applications that shrink their
  code with R8 or ProGuard.
