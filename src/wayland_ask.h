// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// What is asked of a compositor whose configures may have been sent before it
// read that: a wl_display.sync after the request tells when it had.

#ifndef MAUL_WINDOW_SRC_WAYLAND_ASK_H
#define MAUL_WINDOW_SRC_WAYLAND_ASK_H

#include "wayland.h"

// Has a listener told, with the window, once the compositor has read what
// was sent.
struct wl_callback* mwinWaylandAwaitRead(mwinWaylandWindow* window,
                                         const struct wl_callback_listener* listener);

// Asks for a window to be minimized, for the program or by the frame's
// button. It counts as minimized at once, as no configure tells of it, and
// until one activates it that was sent after the compositor had read this.
void mwinWaylandMinimize(mwinWaylandWindow* window);

// Waits no longer for the compositor to read that.
void mwinWaylandForgetMinimize(mwinWaylandWindow* window);

// Takes note that the program gave a windowed window a size of its own, which
// a configure on its way does not know.
void mwinWaylandAskSize(mwinWaylandWindow* window);

// The size a windowed window has as a configure names one: its own, where the
// compositor did not know that as it sent the configure, or else the one
// named, which is the compositor's decision and the window's own from then.
MWIN_NODISCARD mwinSize mwinWaylandNamedSize(mwinWaylandWindow* window, mwinSize named);

// Takes note of a configure that fills the screen: a size that the compositor
// may not know by then is not the one it gives the window back.
void mwinWaylandMissSize(mwinWaylandWindow* window);

// Waits for nothing of a size any more.
void mwinWaylandForgetSize(mwinWaylandWindow* window);

#endif // MAUL_WINDOW_SRC_WAYLAND_ASK_H
