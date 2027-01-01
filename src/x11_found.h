// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The window manager that runs on the X server, if one does, and what it says
// that it can do (EWMH's _NET_SUPPORTING_WM_CHECK and _NET_SUPPORTED).

#ifndef MAUL_WINDOW_SRC_X11_FOUND_H
#define MAUL_WINDOW_SRC_X11_FOUND_H

#include "x11.h"

// Looks whether an EWMH window manager runs: the root names its check
// window, which names itself. A window manager that quit leaves the root's
// property behind, naming a window gone.
void mwinX11FindManager(mwinX11Platform* platform);

// Whether the window manager says that it tells how large its frames are, as
// one that makes frames does.
MWIN_NODISCARD bool mwinX11TellsFrames(const mwinX11Platform* platform);

#endif // MAUL_WINDOW_SRC_X11_FOUND_H
