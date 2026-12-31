// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// What a window manager is late with, step by step, where the test is the
// window manager (x11_manager.h) and says when it does what:
// - a request to show a window has half a second of its own: a wait that was
//   over long before does not have it denied at once, while the window
//   manager has said that the window is back and not mapped it yet;
// - one the window manager does nothing for is denied after that time;
// - a minimized window that is to come back for the keyboard is waited for,
//   whatever is said of it before it does: a request to minimize it is
//   answered once it is minimized again, not before it came back.
// Skipped (exit status 77) without Xvfb.

#include "test_harness.h"
#include "x11_manager.h"

#include "maul-window/event.h"

#include <stdio.h>
#include <time.h>

// Longer than a window manager is given, and what it is surely given.
#define LONG_NS    700000000ull
#define SURELY_NS  400000000ull
#define SOME       10
#define NO_OUTCOME (-1)

typedef enum Phase
{
    phaseMinimized,
    phaseSaidBack,
    phaseShowAsked,
    phaseMapped,
    phaseHidden,
    phaseIgnored,
    phaseMinimizedAnew,
    phaseFocusAsked,
    phaseSaidAgain,
    phaseMinimizeAsked,
    phaseServed,
    phaseDone,
} Phase;

typedef struct Program
{
    Manager manager;
    Phase phase;
    int frames;
    uint64_t phaseNs;
    mwinWindowId window;
    mwinRequestId request;
    int outcome;
    // It left the mode after the request was answered.
    bool left;
} Program;

static mwinWindowState StateNow(mwinContext* context, const Program* program)
{
    mwinWindowState state = {0};
    (void)!mwinWindow_GetState(context, program->window, &state);
    return state;
}

static void MakeMinimized(mwinContext* context, Program* program)
{
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){320.0f, 200.0f};
    def.mode = mwin_modeMinimized;
    CHECK(mwinCreateWindow(context, &def, &program->window, nullptr) == mwin_success, "made");
}

// Whether the window is minimized, by the window manager and by its state.
static bool IsMinimized(mwinContext* context, const Program* program)
{
    return StateNow(context, program).mode == mwin_modeMinimized &&
           StateOf(&program->manager, Handle(context, program->window)) == stateIconic;
}

static void Asked(Program* program, mwinResult asked)
{
    CHECK(asked == mwin_success, "asked for");
    program->outcome = NO_OUTCOME;
    program->left = false;
}

// The first case: the window is said to be back, and mapped only later.
// Whether the phase is over.
static bool ShowLate(mwinContext* context, Program* program, uint64_t sinceNs)
{
    const Manager* manager = &program->manager;
    xcb_window_t window = Handle(context, program->window);
    switch (program->phase)
    {
    case phaseMinimized:
        (void)Manage(&program->manager);
        if (!IsMinimized(context, program) || sinceNs < LONG_NS)
        {
            return false;
        }
        Change(manager, window, manager->atoms[atomHidden], false);
        Put(manager, window, stateNormal);
        return true;
    case phaseSaidBack:
        if (program->frames < SOME)
        {
            return false;
        }
        Asked(program,
              mwinWindow_RequestVisible(context, program->window, true, &program->request));
        return true;
    case phaseShowAsked:
        if (program->frames < SOME)
        {
            return false;
        }
        CHECK(program->outcome == NO_OUTCOME || sinceNs > SURELY_NS,
              "a show is not denied for a wait that was over before");
        xcb_map_window(manager->connection, window);
        return true;
    default:
        if (program->outcome == NO_OUTCOME && sinceNs < STEP_NS)
        {
            return false;
        }
        CHECK(program->outcome == mwin_outcomeDone && StateNow(context, program).visible,
              "it is answered done once the window is mapped");
        Asked(program,
              mwinWindow_RequestVisible(context, program->window, false, &program->request));
        return true;
    }
}

// The second: the window manager does nothing.
static bool ShowIgnored(mwinContext* context, Program* program, uint64_t sinceNs)
{
    if (program->phase == phaseHidden)
    {
        (void)Manage(&program->manager);
    }
    if (program->outcome == NO_OUTCOME && sinceNs < STEP_NS)
    {
        return false;
    }
    if (program->phase == phaseHidden)
    {
        CHECK(program->outcome == mwin_outcomeDone, "hidden");
        Asked(program,
              mwinWindow_RequestVisible(context, program->window, true, &program->request));
        return true;
    }
    CHECK(program->outcome == mwin_outcomeDenied && sinceNs > SURELY_NS,
          "a show the window manager does nothing for is denied after its time");
    CHECK(mwinDestroyWindow(context, program->window) == mwin_success, "destroyed");
    MakeMinimized(context, program);
    return true;
}

// The third: a minimized window is to come back, and is said to be minimized
// once more before it does.
static bool ComeBack(mwinContext* context, Program* program, uint64_t sinceNs)
{
    const Manager* manager = &program->manager;
    xcb_window_t window = Handle(context, program->window);
    if (program->phase == phaseMinimizedAnew || program->phase == phaseServed)
    {
        (void)Manage(&program->manager);
    }
    if (program->frames < SOME)
    {
        return false;
    }
    switch (program->phase)
    {
    case phaseMinimizedAnew:
        if (!IsMinimized(context, program))
        {
            return false;
        }
        Asked(program, mwinWindow_RequestFocus(context, program->window, nullptr));
        return true;
    case phaseFocusAsked:
        Put(manager, window, stateIconic);
        return true;
    case phaseSaidAgain:
        Asked(program, mwinWindow_RequestMode(context, program->window, mwin_modeMinimized,
                                              &program->request));
        return true;
    case phaseMinimizeAsked:
        CHECK(program->outcome == NO_OUTCOME || sinceNs > SURELY_NS,
              "minimizing a window that is to come back waits until it did");
        return true;
    default:
        if (sinceNs < STEP_NS && (program->outcome == NO_OUTCOME || program->frames < 5 * SOME))
        {
            return false;
        }
        CHECK(program->outcome == mwin_outcomeDone && !program->left &&
                  IsMinimized(context, program),
              "and is done once it is minimized again, which it stays");
        return true;
    }
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    MakeMinimized(context, program);
    program->phaseNs = NowNs();
    return mwin_success;
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        const mwinCompletion* completion = &event.data.completion;
        if (event.kind == mwin_eventRequestCompleted && program->request.index1 != 0 &&
            completion->request.index1 == program->request.index1 &&
            completion->request.generation == program->request.generation)
        {
            program->outcome = (int)completion->outcome;
        }
        program->left = program->left ||
                        (event.kind == mwin_eventModeChanged && program->outcome != NO_OUTCOME &&
                         event.data.mode != mwin_modeMinimized);
    }
    program->frames += 1;
    uint64_t sinceNs = NowNs() - program->phaseNs;
    bool over = program->phase <= phaseMapped    ? ShowLate(context, program, sinceNs)
                : program->phase <= phaseIgnored ? ShowIgnored(context, program, sinceNs)
                                                 : ComeBack(context, program, sinceNs);
    // What was sent has reached the X server, and the backend.
    free(xcb_get_input_focus_reply(program->manager.connection,
                                   xcb_get_input_focus(program->manager.connection), nullptr));
    if (over)
    {
        program->phase += 1;
        program->frames = 0;
        program->phaseNs = NowNs();
    }
    else if (sinceNs > 2 * STEP_NS)
    {
        (void)printf("timed out in phase %d\n", (int)program->phase);
        return mwin_frameStop;
    }
    struct timespec pause = {0, 500000};
    // hygiene: yields between frames; a phase ends on a report, within its deadline
    (void)nanosleep(&pause, nullptr);
    return program->phase == phaseDone ? mwin_frameStop : mwin_frameContinue;
}

int main(void)
{
    static Program program;
    ManagerStart(&program.manager, 0, nullptr);
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success && program.phase == phaseDone, "the program runs");
    ManagerStop(&program.manager);
    return s_failures == 0 ? 0 : 1;
}
