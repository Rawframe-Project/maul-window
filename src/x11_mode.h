// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The modes of X11 windows. While a window shows they are the window
// manager's: a request asks it, and _NET_WM_STATE answers, within half a
// second or the request is denied; without a window manager it is
// unsupported. While the
// program keeps a window hidden no window manager holds it, so the mode is
// the program's to write, for the window manager to read as it maps the
// window (ICCCM's WM_HINTS, EWMH's _NET_WM_STATE).

#ifndef MAUL_WINDOW_SRC_X11_MODE_H
#define MAUL_WINDOW_SRC_X11_MODE_H

#include "x11.h"

// Writes the state a window manager reads as it maps a window that is
// hidden, of its mode and style.
void mwinX11SetStates(const mwinX11Platform* platform, const mwinX11Window* window,
                      mwinWindowStyle style);

// Keeps a window above the others, or no longer, as its style says.
void mwinX11KeepAbove(const mwinX11Platform* platform, mwinX11Window* window,
                      mwinWindowStyle style);

// Carries out the mode request at an index, on a monitor's slot or -1: its
// outcome, or -1 for one the window manager answers later.
MWIN_NODISCARD int mwinX11RequestMode(mwinX11Platform* platform, mwinX11Window* window,
                                      uint32_t index, mwinWindowMode mode, int32_t monitor);

// Shows a window in the state it was hidden with: the window manager drops
// the state of a window that is hidden. One it has not let go of yet is
// shown once it has, and the call waits for nothing.
void mwinX11Show(mwinX11Platform* platform, mwinX11Window* window);

// Hides a window, which keeps its mode, or takes the one still asked of the
// window manager. One no window manager took yet is hidden once it has.
void mwinX11Hide(mwinX11Platform* platform, mwinX11Window* window);

// Takes note that a window's _NET_WM_STATE changed.
void mwinX11OnState(mwinX11Platform* platform, uint32_t slot);

// Takes note that a window's WM_STATE changed: a window manager took it, or
// let go of it.
void mwinX11OnManaged(mwinX11Platform* platform, uint32_t slot);

// Takes note that a window was mapped, the last a window manager does as it
// takes a window, so its _NET_WM_STATE holds and what is asked is heard.
void mwinX11OnMapped(mwinX11Platform* platform, uint32_t slot);

// Answers the mode requests the window manager left unanswered past their
// deadline, and does what waited for it as long, at the time now.
void mwinX11CheckDeadlines(mwinX11Platform* platform, uint64_t now);

#endif // MAUL_WINDOW_SRC_X11_MODE_H
