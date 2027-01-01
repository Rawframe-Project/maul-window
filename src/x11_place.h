// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Where an X11 window is and how large, beneath what a window manager makes
// of it: the place and size it has windowed are its own, and a hidden window
// has them again as it shows, whatever the window manager left it with.

#ifndef MAUL_WINDOW_SRC_X11_PLACE_H
#define MAUL_WINDOW_SRC_X11_PLACE_H

#include "x11.h"

// Finds where the X server has a window's content on the root window. False
// when it does not answer.
MWIN_NODISCARD bool mwinX11FindPlace(const mwinX11Platform* platform, const mwinX11Window* window,
                                     int32_t place[2]);

// Keeps the place and size of a window that is windowed: a window manager may
// move and size one before it says that it is not any more, so those count
// that stay.
void mwinX11KeepOwn(const mwinX11Platform* platform, mwinX11Window* window);

// Notes how a hidden window is as the window manager lets go of it: by a mode
// the user gave it that nobody heard of, or at its frame's corner, where
// metacity leaves one.
void mwinX11NoteLeft(const mwinX11Platform* platform, mwinX11Window* window);

// Whether a hidden window is to have its own place again as it shows. Not one
// that another program moved, which is neither where the window manager let
// go of it nor where it was asked to be last.
MWIN_NODISCARD bool mwinX11TakesOwnPlace(const mwinX11Platform* platform,
                                         const mwinX11Window* window);

// Whether a hidden window is to have its own size again as it shows, by the
// same rule.
MWIN_NODISCARD bool mwinX11TakesOwnSize(const mwinX11Platform* platform,
                                        const mwinX11Window* window);

// Whether a window was put into its frame just now, sooner than a user can act
// on it: a mode that it loses then is the window manager's doing, whatever size
// it comes out in.
MWIN_NODISCARD bool mwinX11JustFramed(const mwinX11Window* window);

// Whether a window has its own width and is lower than its own size by no more
// than the window manager's frame is high: what Mutter leaves of one as it
// puts it into the frame, and a user or an extension that sizes it does not.
MWIN_NODISCARD bool mwinX11LostFrame(const mwinX11Platform* platform, const mwinX11Window* window);

// Takes note that a window is to have a window manager's decoration, or no
// longer. Mutter puts it into a frame, or takes it out of one, some time after
// that, and gives it another size and no mode with it.
void mwinX11OnRedecorated(mwinX11Platform* platform, mwinX11Window* window, bool decorated);

// Whether a windowed window lost its own size or place since its decoration
// changed: it is higher or lower by a frame, or the program asked it back from
// a mode and it came back in another size or elsewhere, as Mutter takes those
// of the mode for the window's. It is to have its own again.
MWIN_NODISCARD bool mwinX11LostOwn(const mwinX11Platform* platform, mwinX11Window* window);

// Takes note that a window was put into another: a window manager's frame, or
// the root window again, which moves it.
void mwinX11OnReparented(mwinX11Platform* platform, uint32_t slot, bool framed);

// The place that centers a window of a size on a monitor, by its slot, so that
// a window manager finds it there.
void mwinX11CenterOn(const mwinX11Platform* platform, int32_t monitor, const uint32_t size[2],
                     uint32_t placeOut[2]);

// How often in a row a window manager takes maximized away on that way until it
// counts as one that always does as a window fills the screen.
#define MWIN_X11_FILLS_ALONE 2

// Begins the way of a window out of full screen and back, on which it is given
// its own size and a place: its own where that is on the monitor it fills,
// else one in the middle of that.
void mwinX11BeginRefill(const mwinX11Platform* platform, mwinX11Window* window,
                        uint32_t placeOut[2]);

// Takes note of a place and size that the X server told: whether the program is
// not to hear of it yet, as the window is on that way, or lost its size in full
// screen and may be sent on it.
MWIN_NODISCARD bool mwinX11HoldsPlace(const mwinX11Platform* platform, mwinX11Window* window,
                                      const xcb_configure_notify_event_t* event);

// Takes note of the mode that _NET_WM_STATE has: whether the window is on that
// way, so that the program is not told of it.
MWIN_NODISCARD bool mwinX11OnRefill(mwinX11Platform* platform, mwinX11Window* window,
                                    mwinWindowMode mode);

// Ends that way once the window is as it was or the time is over: whether it
// ended just now, so that what the window has is to be told.
MWIN_NODISCARD bool mwinX11EndRefill(mwinX11Window* window);

#endif // MAUL_WINDOW_SRC_X11_PLACE_H
