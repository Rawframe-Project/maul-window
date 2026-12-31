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
//   answered once it is minimized again, not before it came back;
// - a maximized window the user minimizes, of which the program has heard only
//   that it is unmapped, or nothing, comes back for the mode it asks for then;
// - a window the user makes fullscreen as the program hides it has its own
//   size again when it is shown;
// - a window that was asked to be minimized once more as it was, and that the
//   user brings back before the window manager reads that, has the mode asked
//   for after it.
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
    phaseMaximized,
    phaseHalfway,
    phaseHalfwayAsked,
    phaseBack,
    phaseUnheard,
    phaseWindowed,
    phaseHideAsked,
    phaseFilled,
    phaseOwnSize,
    phaseMinimizedLast,
    phaseAskedAgain,
    phaseBroughtBack,
    phaseUnread,
    phaseRead,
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

static void AskMode(mwinContext* context, Program* program, mwinWindowMode mode)
{
    Asked(program, mwinWindow_RequestMode(context, program->window, mode, &program->request));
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
        AskMode(context, program, mwin_modeMinimized);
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
        AskMode(context, program, mwin_modeMaximized);
        return true;
    }
}

static bool IsMaximized(mwinContext* context, const Program* program)
{
    const Manager* manager = &program->manager;
    xcb_window_t window = Handle(context, program->window);
    mwinWindowState state = StateNow(context, program);
    return state.mode == mwin_modeMaximized && state.visible && Mapped(manager, window) &&
           StateOf(manager, window) == stateNormal && Has(manager, window, atomVertical);
}

// The fourth: the user minimizes a maximized window, and the program asks for
// maximized before it has heard all of it.
static bool MinimizedMeanwhile(mwinContext* context, Program* program, uint64_t sinceNs)
{
    Manager* manager = &program->manager;
    xcb_window_t window = Handle(context, program->window);
    if (program->phase == phaseHalfway || program->phase == phaseHalfwayAsked)
    {
        if (program->frames < SOME)
        {
            return false;
        }
        if (program->phase == phaseHalfway)
        {
            AskMode(context, program, mwin_modeMaximized);
            return true;
        }
        CHECK(program->outcome == NO_OUTCOME || sinceNs > SURELY_NS,
              "a mode is not answered while the window may be on its way to minimized");
        Change(manager, window, manager->atoms[atomHidden], true);
        return true;
    }
    (void)Manage(manager);
    bool answered = program->outcome != NO_OUTCOME && program->frames >= 5 * SOME;
    if (sinceNs < STEP_NS && !(answered && IsMaximized(context, program)))
    {
        return false;
    }
    CHECK(program->outcome == mwin_outcomeDone && IsMaximized(context, program),
          "a window minimized before it was asked for a mode comes back in it");
    if (program->phase == phaseMaximized)
    {
        // All but the last of what a window manager says as it minimizes one.
        KeptOf(manager, window)->unmaps += 1;
        xcb_unmap_window(manager->connection, window);
        Put(manager, window, stateIconic);
    }
    if (program->phase == phaseBack)
    {
        // In one frame, so that nothing of it is heard.
        Iconify(manager, window);
        xcb_flush(manager->connection);
        AskMode(context, program, mwin_modeMaximized);
    }
    if (program->phase == phaseUnheard)
    {
        AskMode(context, program, mwin_modeWindowed);
    }
    return true;
}

// The fifth: the user makes a window fullscreen as the program hides it.
static bool FilledMeanwhile(mwinContext* context, Program* program, uint64_t sinceNs)
{
    Manager* manager = &program->manager;
    xcb_window_t window = Handle(context, program->window);
    mwinWindowState state = StateNow(context, program);
    if (program->phase == phaseHideAsked)
    {
        // The request is with the window manager, which did nothing of it yet.
        if (program->frames < 2)
        {
            return false;
        }
        Change(manager, window, manager->atoms[atomFullscreen], true);
        Fill(manager, window, true);
        return true;
    }
    (void)Manage(manager);
    if (sinceNs < STEP_NS && (program->outcome == NO_OUTCOME || program->frames < 5 * SOME))
    {
        return false;
    }
    bool own = state.mode == mwin_modeWindowed && state.size.width == 320.0f &&
               state.size.height == 200.0f;
    if (program->phase == phaseFilled)
    {
        CHECK(program->outcome == mwin_outcomeDone && !Mapped(manager, window), "hidden");
        CHECK(state.size.width == (float)SCREEN_WIDTH, "as large as the user made it");
        Asked(program,
              mwinWindow_RequestVisible(context, program->window, true, &program->request));
        return true;
    }
    CHECK(program->outcome == mwin_outcomeDone && own && state.visible,
          "a window shows windowed, in its own size");
    if (program->phase == phaseWindowed)
    {
        Asked(program,
              mwinWindow_RequestVisible(context, program->window, false, &program->request));
    }
    if (program->phase == phaseOwnSize)
    {
        AskMode(context, program, mwin_modeMinimized);
    }
    return true;
}

// The sixth: a request to minimize a minimized window is read late.
static bool MinimizedAgain(mwinContext* context, Program* program, uint64_t sinceNs)
{
    Manager* manager = &program->manager;
    xcb_window_t window = Handle(context, program->window);
    mwinWindowMode mode = StateNow(context, program).mode;
    if (program->phase == phaseMinimizedLast || program->phase == phaseRead)
    {
        (void)Manage(manager);
    }
    if (program->frames < SOME)
    {
        return false;
    }
    switch (program->phase)
    {
    case phaseMinimizedLast:
        if (!IsMinimized(context, program) || program->outcome == NO_OUTCOME)
        {
            return false;
        }
        AskMode(context, program, mwin_modeMinimized);
        return true;
    case phaseAskedAgain:
        CHECK(program->outcome == mwin_outcomeDone, "one that is minimized is so at once");
        BringBack(manager, window);
        return true;
    case phaseBroughtBack:
        CHECK(mode == mwin_modeWindowed, "the user brought it back");
        AskMode(context, program, mwin_modeWindowed);
        return true;
    case phaseUnread:
        CHECK(program->outcome == NO_OUTCOME || sinceNs > SURELY_NS,
              "a mode is not answered while a request to minimize may be unread");
        return true;
    default:
        if (sinceNs < STEP_NS && (program->outcome == NO_OUTCOME || program->frames < 5 * SOME))
        {
            return false;
        }
        CHECK(program->outcome == mwin_outcomeDone && mode == mwin_modeWindowed &&
                  Mapped(manager, window) && StateOf(manager, window) == stateNormal,
              "a window asked for windowed last is so once all is read");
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
                : program->phase <= phaseServed  ? ComeBack(context, program, sinceNs)
                : program->phase <= phaseUnheard ? MinimizedMeanwhile(context, program, sinceNs)
                : program->phase <= phaseOwnSize ? FilledMeanwhile(context, program, sinceNs)
                                                 : MinimizedAgain(context, program, sinceNs);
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
