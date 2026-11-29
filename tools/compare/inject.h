// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The injector: a child process that feeds the harness input through
// the window system's own paths, so that each library reads it as it
// reads a user's. Keys and pointer motion go through the X server's
// XTEST extension on a connection of the injector's own; gamepad
// buttons through a virtual device of /dev/uinput. Each command is
// answered once what it injected waits for the harness: the X server
// has handled the requests (a round trip after them), or the kernel
// holds the device's events.
//
// The injector runs in its own process so that none of its work is
// timed in the harness's frames.

#ifndef MAUL_WINDOW_COMPARE_INJECT_H
#define MAUL_WINDOW_COMPARE_INJECT_H

#include <stdbool.h>

typedef enum InjectCommand
{
    // Points at the screen's middle and gives the window under the
    // pointer the keyboard's focus.
    injectFocus = 'f',
    // A batch of presses and releases of one key.
    injectKeys = 'k',
    // A batch of pointer motions.
    injectMouse = 'm',
    // Makes the virtual gamepad.
    injectMakePad = 'p',
    // A batch of the gamepad's button changes.
    injectPad = 'g',
} InjectCommand;

typedef struct Injector
{
    int pid;
    int to;
    int from;
} Injector;

// Starts the injector; false where it cannot reach the X server or, for
// a pad, /dev/uinput.
bool InjectStart(Injector* injector, bool pad);

// Sends a command and waits for its answer: false where it failed.
bool Inject(Injector* injector, InjectCommand command);

// Stops the injector and waits for it.
void InjectStop(Injector* injector);

#endif // MAUL_WINDOW_COMPARE_INJECT_H
