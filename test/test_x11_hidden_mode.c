// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The X11 backend's windows made in a mode, or asked for one while they
// are hidden, read back from what the window manager made of them
// (WM_STATE, _NET_WM_STATE) and from the program's own state:
// - a hidden window has the mode of its def, or the one asked for since,
//   and stays hidden;
// - a place asked for while it is hidden is where it shows, and shows
//   again;
// - shown, the window manager gives it that mode, and again once it was
//   hidden and shown, minimized or not, always on top as before;
// - asked to be windowed it is, a minimized one included.
// - the same for what is asked in the frame that makes the window, and for
//   one hidden and shown in one frame, which the window manager has not
//   let go of when it is to show again;
// - one that does not resize is bounded to its size again after it was
//   fullscreen.
// The window manager is x11_manager.h's, or the one that runs with the
// argument "running".
// The test's own window manager takes every case twice, the second time with
// what Mutter does otherwise.
// Skipped (exit status 77) without Xvfb.

#include "test_harness.h"
#include "x11_manager.h"

#include "maul-window/event.h"

#include <stdio.h>
#include <time.h>

#define WIDTH  320
#define HEIGHT 200
// Where a window is placed, and how far a frame may move its client area.
#define PLACE_X 400.0f
#define PLACE_Y 300.0f
#define FRAME   60.0f

// A window: its def's mode and whether it is made visible, the mode asked
// for while it is hidden (-1 for none), and the one it is to show in.
typedef struct Case
{
    mwinWindowMode mode;
    bool visible;
    int asked;
    mwinWindowMode shown;
    const char* what;
    // Placed at PLACE while it is hidden.
    bool placed;
    // Asked for the mode, or to be hidden, in the frame that makes it.
    bool atOnce;
    // Does not resize.
    bool fixed;
} Case;

static const Case s_cases[] = {
    {.mode = mwin_modeWindowed, .asked = -1, .shown = mwin_modeWindowed, .what = "made hidden"},
    {.mode = mwin_modeWindowed,
     .asked = -1,
     .shown = mwin_modeWindowed,
     .what = "placed while hidden",
     .placed = true},
    {.mode = mwin_modeMaximized,
     .asked = -1,
     .shown = mwin_modeMaximized,
     .what = "made hidden and maximized"},
    {.mode = mwin_modeMinimized,
     .asked = -1,
     .shown = mwin_modeMinimized,
     .what = "made hidden and minimized"},
    {.mode = mwin_modeBorderlessFullscreen,
     .asked = -1,
     .shown = mwin_modeBorderlessFullscreen,
     .what = "made hidden and fullscreen"},
    {.mode = mwin_modeWindowed,
     .asked = mwin_modeMaximized,
     .shown = mwin_modeMaximized,
     .what = "maximized while hidden"},
    {.mode = mwin_modeMaximized,
     .asked = mwin_modeMinimized,
     .shown = mwin_modeMinimized,
     .what = "minimized while hidden"},
    {.mode = mwin_modeMinimized,
     .asked = mwin_modeWindowed,
     .shown = mwin_modeWindowed,
     .what = "windowed while hidden"},
    {.mode = mwin_modeMaximized,
     .asked = -1,
     .shown = mwin_modeMaximized,
     .what = "made maximized",
     .visible = true},
    {.mode = mwin_modeMinimized,
     .asked = -1,
     .shown = mwin_modeMinimized,
     .what = "made minimized",
     .visible = true},
    {.mode = mwin_modeMaximized,
     .asked = mwin_modeWindowed,
     .shown = mwin_modeWindowed,
     .what = "made maximized, windowed at once",
     .visible = true,
     .atOnce = true},
    {.mode = mwin_modeWindowed,
     .asked = mwin_modeMaximized,
     .shown = mwin_modeMaximized,
     .what = "made windowed, maximized at once",
     .visible = true,
     .atOnce = true},
    {.mode = mwin_modeMaximized,
     .asked = -1,
     .shown = mwin_modeMaximized,
     .what = "made maximized, hidden at once",
     .visible = true,
     .atOnce = true},
    {.mode = mwin_modeWindowed,
     .asked = -1,
     .shown = mwin_modeWindowed,
     .what = "does not resize",
     .visible = true,
     .fixed = true},
};
#define CASE_COUNT (sizeof(s_cases) / sizeof(s_cases[0]))

typedef enum Phase
{
    phaseMade,
    phaseAsked,
    phaseShown,
    phaseHidden,
    phaseShownAgain,
    phaseBlinked,
    phaseFullscreen,
    phaseWindowed,
} Phase;

typedef struct Program
{
    Manager manager;
    size_t at;
    Phase phase;
    uint64_t startNs;
    mwinWindowId window;
    mwinRequestId request;
    // The outcome of the request, -1 before it, and how often the window was
    // told to be hidden since the phase began.
    int outcome;
    int hides;
} Program;

static mwinResult Create(mwinContext* context, Program* program)
{
    const Case* window = &s_cases[program->at];
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){(float)WIDTH, (float)HEIGHT};
    def.mode = window->mode;
    def.visible = window->visible;
    def.style |= mwin_styleAlwaysOnTop;
    def.style &= window->fixed ? ~(mwinWindowStyle)mwin_styleResizable : def.style;
    program->phase = def.visible ? phaseShown : phaseMade;
    program->startNs = NowNs();
    program->outcome = -1;
    program->hides = 0;
    mwinResult made = mwinCreateWindow(context, &def, &program->window, &program->request);
    if (made != mwin_success || !window->atOnce)
    {
        return made;
    }
    if (window->asked >= 0)
    {
        return mwinWindow_RequestMode(context, program->window, (mwinWindowMode)window->asked,
                                      &program->request);
    }
    program->phase = phaseAsked;
    return mwinWindow_RequestVisible(context, program->window, false, &program->request);
}

// Whether the window manager is told to keep the window at its def's size.
static bool Bounded(const Program* program, xcb_window_t window)
{
    uint32_t hints[18] = {0};
    (void)Values(&program->manager, window, XCB_ATOM_WM_NORMAL_HINTS, hints, 18);
    return hints[5] == WIDTH && hints[6] == HEIGHT && hints[7] == WIDTH && hints[8] == HEIGHT;
}

static bool Placed(mwinPosition at)
{
    return at.x >= PLACE_X && at.x <= PLACE_X + FRAME && at.y >= PLACE_Y && at.y <= PLACE_Y + FRAME;
}

// Whether the phase's work is seen: the request answered, and the window as
// the window manager and the program are to have it.
static bool Settled(mwinContext* context, const Program* program)
{
    if (program->outcome < 0)
    {
        return false;
    }
    const Case* window = &s_cases[program->at];
    xcb_window_t handle = Handle(context, program->window);
    mwinWindowState state = {0};
    (void)!mwinWindow_GetState(context, program->window, &state);
    switch (program->phase)
    {
    case phaseMade:
        return state.mode == window->mode && StateOf(&program->manager, handle) == stateWithdrawn;
    case phaseAsked:
    case phaseHidden:
        return state.mode == window->shown && !state.visible &&
               !Mapped(&program->manager, handle) &&
               StateOf(&program->manager, handle) == stateWithdrawn;
    case phaseShown:
    case phaseShownAgain:
        return state.mode == window->shown && Given(&program->manager, handle, window->shown) &&
               state.visible == (window->shown != mwin_modeMinimized) &&
               // A window manager may lift a fullscreen window without the state.
               (window->shown == mwin_modeBorderlessFullscreen ||
                Has(&program->manager, handle, atomAbove)) &&
               (!window->placed || Placed(state.position));
    case phaseBlinked:
        return program->hides > 0 && state.mode == window->shown && state.visible &&
               Given(&program->manager, handle, window->shown) &&
               (window->shown == mwin_modeBorderlessFullscreen ||
                Has(&program->manager, handle, atomAbove));
    case phaseFullscreen:
        return state.mode == mwin_modeBorderlessFullscreen &&
               Given(&program->manager, handle, mwin_modeBorderlessFullscreen) &&
               state.size.width > (float)WIDTH;
    default:
        return state.mode == mwin_modeWindowed && state.visible &&
               Given(&program->manager, handle, mwin_modeWindowed) &&
               (!window->fixed || (Bounded(program, handle) && state.size.width == (float)WIDTH));
    }
}

static void Report(mwinContext* context, const Program* program, bool settled)
{
    static const char* const phases[] = {"made",        "asked",   "shown",      "hidden",
                                         "shown again", "blinked", "fullscreen", "windowed"};
    xcb_window_t handle = Handle(context, program->window);
    mwinWindowState state = {0};
    (void)!mwinWindow_GetState(context, program->window, &state);
    printf("%s, %s, %s: outcome %d, mode %d, visible %d, state %u, maximized %d, fullscreen %d, "
           "hidden %d, above %d, at %d %d, size %d\n",
           settled ? "ok" : "LATE", s_cases[program->at].what, phases[program->phase],
           program->outcome, (int)state.mode, state.visible,
           (unsigned)StateOf(&program->manager, handle),
           Has(&program->manager, handle, atomVertical),
           Has(&program->manager, handle, atomFullscreen),
           Has(&program->manager, handle, atomHidden), Has(&program->manager, handle, atomAbove),
           (int)state.position.x, (int)state.position.y, (int)state.size.width);
}

static void Advance(mwinContext* context, Program* program)
{
    const Case* window = &s_cases[program->at];
    mwinResult asked = mwin_success;
    program->outcome = -1;
    program->hides = 0;
    program->startNs = NowNs();
    if (program->phase == phaseMade && window->asked >= 0)
    {
        asked = mwinWindow_RequestMode(context, program->window, (mwinWindowMode)window->asked,
                                       &program->request);
        program->phase = phaseAsked;
    }
    else if (program->phase == phaseMade && window->placed)
    {
        asked = mwinWindow_RequestPosition(context, program->window,
                                           (mwinPosition){PLACE_X, PLACE_Y}, &program->request);
        program->phase = phaseAsked;
    }
    else if (program->phase == phaseShown || program->phase == phaseMade ||
             program->phase == phaseAsked || program->phase == phaseHidden)
    {
        asked = mwinWindow_RequestVisible(context, program->window, program->phase != phaseShown,
                                          &program->request);
        program->phase = program->phase == phaseShown    ? phaseHidden
                         : program->phase == phaseHidden ? phaseShownAgain
                                                         : phaseShown;
    }
    else if (program->phase == phaseShownAgain && window->shown != mwin_modeMinimized)
    {
        // Hidden and shown in one frame.
        asked = mwinWindow_RequestVisible(context, program->window, false, nullptr);
        CHECK(asked == mwin_success, "hidden");
        asked = mwinWindow_RequestVisible(context, program->window, true, &program->request);
        program->phase = phaseBlinked;
    }
    else if (program->phase == phaseBlinked && window->fixed)
    {
        asked = mwinWindow_RequestMode(context, program->window, mwin_modeBorderlessFullscreen,
                                       &program->request);
        program->phase = phaseFullscreen;
    }
    else if (program->phase == phaseShownAgain || program->phase == phaseBlinked ||
             program->phase == phaseFullscreen)
    {
        asked =
            mwinWindow_RequestMode(context, program->window, mwin_modeWindowed, &program->request);
        program->phase = phaseWindowed;
    }
    else
    {
        asked = mwinDestroyWindow(context, program->window);
        program->at += 1;
        if (program->at == CASE_COUNT && !program->manager.runs && !program->manager.likeMutter)
        {
            // All of them again.
            program->manager.likeMutter = true;
            program->at = 0;
        }
        if (asked == mwin_success && program->at < CASE_COUNT)
        {
            asked = Create(context, program);
        }
    }
    CHECK(asked == mwin_success, "the next step asked for");
}

static mwinResult Init(mwinContext* context, void* user)
{
    return Create(context, user);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        const mwinCompletion* completion = &event.data.completion;
        program->hides += event.kind == mwin_eventHidden;
        if (event.kind == mwin_eventRequestCompleted &&
            completion->request.index1 == program->request.index1 &&
            completion->request.generation == program->request.generation)
        {
            program->outcome = completion->outcome;
        }
    }
    if (!program->manager.runs)
    {
        (void)Manage(&program->manager);
    }
    bool settled = Settled(context, program);
    if (settled || NowNs() - program->startNs > STEP_NS)
    {
        Report(context, program, settled);
        CHECK(settled && program->outcome == mwin_outcomeDone, s_cases[program->at].what);
        if (!settled && !program->manager.runs)
        {
            // Every later step would wait as long; the nightly job sees all.
            return mwin_frameStop;
        }
        Advance(context, program);
    }
    struct timespec pause = {0, 1000000};
    // hygiene: yields between frames; the wait ends on a report, within the deadline
    (void)nanosleep(&pause, nullptr);
    return program->at == CASE_COUNT ? mwin_frameStop : mwin_frameContinue;
}

int main(int argc, char** argv)
{
    static Program program;
    ManagerStart(&program.manager, argc, argv);
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success && program.at == CASE_COUNT, "the program runs");
    ManagerStop(&program.manager);
    return s_failures == 0 ? 0 : 1;
}
