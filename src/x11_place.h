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

// Whether a window has its own width and is lower than its own size by no more
// than the window manager's frame is high: what Mutter leaves of one as it
// puts it into the frame, and a user or an extension that sizes it does not.
MWIN_NODISCARD bool mwinX11LostFrame(const mwinX11Platform* platform, const mwinX11Window* window);

// Takes note that a window was put into another: a window manager's frame, or
// the root window again, which moves it.
void mwinX11OnReparented(mwinX11Platform* platform, uint32_t slot, bool framed);

#endif // MAUL_WINDOW_SRC_X11_PLACE_H
