# Wayland

## Protocol code without global state

The headers `wayland-scanner` writes call `libwayland-client` by name from inline functions. GLFW and SDL redirect those names to a process-wide table of function pointers; the family allows no global mutable state, and a static link with another library that generated the same protocol code would define its interfaces twice. So:

- the protocol code is generated at build time from the XML ([cmake/Wayland.cmake](../../cmake/Wayland.cmake)), every interface renamed with an `mwin_` prefix so definitions never collide;
- the headers' inline wrappers are never called: their libwayland names are poisoned, and requests go through `mwinWlRequest` and the context's table.

`protocols/` vendors the two protocols newer than the oldest `wayland-protocols` the build supports (xdg-toplevel-icon-v1, color-management-v1).

## Globals and versions

`wl_compositor` and `xdg_wm_base` are required; everything else is used when the compositor has it, and each global is bound at the lower of the compositor's version and the version the backend implements. A request whose protocol is missing answers unsupported.

## Windows and modes

A window is an `xdg_toplevel`; its first configure makes it. The compositor decides modes, so its configures answer a mode request: done when granted, denied otherwise. Minimizing is answered at once, since no configure reports it, and a mode request it supersedes no longer waits for the next configure. A configure that says activated brings a minimized window back, but only once the compositor had read the request to minimize, which another `wl_display.sync` tells. A configure answers a mode request when it grants the mode, or once the compositor had read the request, which a `wl_display.sync` after it tells: one sent before says nothing about it. That holds for the first configure too, since no other may come for a mode asked for before it. Some compositors send none for a mode they refuse, or that the window has (sway, labwc and weston do so), so half a second after the request was read the last configure answers it. A size asked for before the first configure is the size the window is made with, and a request to show the window before it is answered with it. A configure of 0 by 0 leaves the size to the window: a windowed one takes the size it had last as it was windowed, since weston sends no other to a window that leaves full screen. Wayland gives no window a place, and has no request for visibility, aspect ratio or opacity: a window is on the screen once the renderer gives it a picture, so one made hidden is told shown when the program asks for that, and hiding a shown one is unsupported.

With the viewporter, the surface's logical size is its viewport's destination and the renderer's buffer is in pixels at any scale, fractional scaling included; without it, the scale is the integer buffer scale. The compositor's numbers are taken as given only where nothing overflows: a configure's width or height past 2^24, which a window's float size no longer holds exactly, or a height the caption leaves nothing of, is taken as no size; a fractional scale rounds up to the whole scale images are drawn at in 64 bits, so that no scale wraps to 0; and the frame or a theme cursor whose buffer `wl_shm` could not describe (a 32-bit stride, offset and pool size) at the scale and size given is not drawn or loaded, the window shown without it.

Focus requests use xdg-activation: a token is asked for with the latest input serial and the focused surface, then the window is activated with it. The compositor says nothing back, so done means the activation was asked for. The first window shown, as it is made or later, activates itself with the launcher's `XDG_ACTIVATION_TOKEN`. The variable is read and removed once, as the context starts, so that the program's own children do not take it; removing it later, when the window shows, would race with a `getenv` on a thread the program has started since. A token of `MWIN_WAYLAND_TOKEN_BYTES` or more is removed and not used.

## The frame the backend draws

Where the compositor has no xdg-decoration, or prefers client-side decorations, a decorated window gets a frame of the backend's own ([wayland_frame.c](../../src/wayland_frame.c)): six subsurfaces committing on their own, so the frame shows without the renderer. A 28-unit caption in the system's theme, its close, maximize and minimize buttons a subsurface of their own over its right end, drawn as anti-aliased shapes ([caption.c](../../src/caption.c)) with no title text, and 6-unit invisible margins for resizing. With the viewporter, the caption and the margins are a buffer of one pixel each that a viewport stretches, so a window's first configure draws and hands over the buttons' pixels alone, not the frame's: a compositor reads and composites every pixel of a buffer, and drawing the whole caption made a new window four times slower than GLFW's. The backend keeps those buffers for every window of one image scale and theme: the clear pixel, the caption's pixel and the buttons with none under the pointer, normal and maximized, drawn once into one pool and attached to every such window's parts, as a `wl_buffer` may show on many surfaces. There is one such pool at a time, of 8 + 2 x (84S x 28S x 4) bytes at image scale S: 18.8 KB at scale 1, 75 KB at 2 and 169 KB at 3. They are kept while no window shows them, so a program that makes and destroys windows does not draw them again, and are made anew for a window of another scale or theme once no window shows them, and freed with the backend. A window with a button under the pointer, one narrower than its buttons, or one of another scale or theme while the kept ones show draws its own. Without the viewporter, every part is drawn at its size and scale; a margin's pixels are the new memory file's zeros. Pointer input on the buttons is taken as on the caption, at the place they cover. The window geometry includes the caption, so the compositor's sizes are the frame's and the content is smaller by the caption. Pointer input on the frame never reaches the program. A popup draws no frame; a custom chrome window asks for client-side decorations and draws its own.

## Popups

A popup is an `xdg_popup` of its owner's surface with a positioner anchored at the top left of the owner's window geometry; the offset adds the caption. The protocol forbids an anchor rectangle outside the geometry, but an offset may leave it. The compositor may slide or flip the popup onto the output, and its configure says where, which is what the program is told. A menu grabs the seat with the latest input's serial; without one it shows without the keyboard, since the compositor would dismiss it at once.

## Input

- The first seat's pointer events are gathered into frames, so a frame posts at most one motion, before its buttons, and one wheel record. A wheel turn counts high-resolution steps (120ths of a detent), else discrete steps, else continuous distance at ten units to a detent, never adding the kinds together.
- Held keys repeat at the compositor's rate from the pump, at most eight per pump after a stall.
- A captured cursor is a locked pointer with the relative pointer's unaccelerated motion; a confined one a confined pointer. Constraints are persistent, so the compositor applies them again whenever the pointer returns.
- Touches are followed sixteen at a time, by the compositor's id; a touch that goes down past them is left out all its life, and the window gets `mwin_eventInputStateReset` in its place, as for any discrete record lost.
- Pens come from the tablet protocol: once a client binds the tablet seat, the compositor stops emulating the pointer for its tools. Tablets are kept until removed, since a compositor tells a tool near a surface only to a client that kept its tablet. A pressure past the protocol's 65535 is held to full pressure, and tilts to 90 degrees from upright, as on X11. A compositor need not release a button when a tool moves to another surface, so a tool that leaves a window, or is removed, with its barrel button held lets go of it there, and a release that comes later for a button not held is no record.
- Cursor shapes use the cursor shape protocol, or else the cursor theme through `libwayland-cursor`.

## The pump

It never waits: it flushes, reads what has arrived and dispatches it. Selection and drop transfers run through non-blocking pipes a piece at each pump ([Clipboard and drops](clipboard-and-drops.md)).
