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
// - a window that was asked to be minimized once more as it was, and that the
//   user brings back before the window manager reads that, has the mode asked
//   for after it;
// - a window that is asked for a size and hidden before the window manager
//   has given it shows in that size, and so does one the user makes
//   fullscreen or maximizes as the program hides it, where it was.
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
    phaseMinimizedLast,
    phaseAskedAgain,
    phaseBroughtBack,
    phaseUnread,
    phaseRead,
    phaseSizeAsked,
    phaseSizeHidden,
    phaseSizeShown,
    phaseHideAsked,
    phaseFilled,
    phaseOwnSize,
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
    // How often it was sized as it was hidden: by the program, as the user
    // maximized it, and by both, the user making it fullscreen.
    int sized;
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

static void AskSize(mwinContext* context, const Program* program, mwinSize size)
{
    CHECK(mwinWindow_RequestSize(context, program->window, size, nullptr) == mwin_success, "sized");
}

// The fifth: a request to minimize a minimized window is read late.
static bool MinimizedAgain(mwinContext* context, Program* program, uint64_t sinceNs)
{
    Manager* manager = &program->manager;
    xcb_window_t window = Handle(context, program->window);
    mwinWindowMode mode = StateNow(context, program).mode;
    if (program->phase <= phaseMinimizedLast || program->phase == phaseRead)
    {
        (void)Manage(manager);
    }
    if (program->frames < SOME)
    {
        return false;
    }
    switch (program->phase)
    {
    case phaseWindowed:
        if (mode != mwin_modeWindowed || program->outcome == NO_OUTCOME)
        {
            return false;
        }
        AskMode(context, program, mwin_modeMinimized);
        return true;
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
        AskSize(context, program, (mwinSize){400.0f, 260.0f});
        // Away from the corner, where a window that fills the screen is.
        CHECK(mwinWindow_RequestPosition(context, program->window, (mwinPosition){120.0f, 90.0f},
                                         nullptr) == mwin_success,
              "placed");
        return true;
    }
}

static void AskVisible(mwinContext* context, Program* program, bool visible)
{
    Asked(program, mwinWindow_RequestVisible(context, program->window, visible, &program->request));
}

// The user maximizes the window, or makes it fullscreen.
static void FillByUser(Program* program, xcb_window_t window)
{
    Manager* manager = &program->manager;
    if (program->sized == 2)
    {
        Change(manager, window, manager->atoms[atomFullscreen], true);
        Fill(manager, window, true);
        return;
    }
    static const uint32_t work[4] = {0, 0, SCREEN_WIDTH, SCREEN_HEIGHT - 40};
    Change(manager, window, manager->atoms[atomVertical], true);
    Change(manager, window, manager->atoms[atomHorizontal], true);
    xcb_configure_window(manager->connection, window,
                         XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH |
                             XCB_CONFIG_WINDOW_HEIGHT,
                         work);
}

// The sixth: a window sized as the program hides it, by the program or by a
// mode the user gives it. Nothing is served until the hide was sent.
static bool SizedMeanwhile(mwinContext* context, Program* program, uint64_t sinceNs)
{
    static const mwinSize sizes[] = {{400.0f, 260.0f}, {400.0f, 260.0f}, {250.0f, 310.0f}};
    Manager* manager = &program->manager;
    xcb_window_t window = Handle(context, program->window);
    mwinWindowState state = StateNow(context, program);
    if (program->phase == phaseSizeAsked || program->phase == phaseHideAsked)
    {
        if (program->frames < 3)
        {
            return false;
        }
        if (program->phase == phaseHideAsked)
        {
            FillByUser(program, window);
            return true;
        }
        AskVisible(context, program, false);
        program->phase = program->sized == 0 ? phaseSizeAsked : phaseSizeShown;
        return true;
    }
    if (program->phase == phaseFilled && program->frames < SOME)
    {
        return false;
    }
    (void)Manage(manager);
    if (sinceNs < STEP_NS && (program->outcome == NO_OUTCOME || program->frames < 5 * SOME))
    {
        return false;
    }
    CHECK(program->outcome == mwin_outcomeDone, "shown or hidden");
    if (program->phase == phaseSizeHidden || program->phase == phaseFilled)
    {
        CHECK(program->phase == phaseSizeHidden || state.size.width == (float)SCREEN_WIDTH,
              "as wide as the user made it");
        AskVisible(context, program, true);
        return true;
    }
    mwinSize size = sizes[program->sized];
    CHECK(state.visible && state.mode == mwin_modeWindowed && state.size.width == size.width &&
              state.size.height == size.height,
          "a window sized as it is hidden shows in the size asked for last");
    CHECK(state.position.x == 120.0f && state.position.y == 90.0f, "and where it was");
    program->sized += 1;
    if (program->sized == 1)
    {
        AskVisible(context, program, false);
        program->phase = phaseSizeShown;
    }
    else if (program->sized == 2)
    {
        AskSize(context, program, sizes[2]);
        program->phase = phaseRead;
    }
    return true;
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
                : program->phase <= phaseRead    ? MinimizedAgain(context, program, sinceNs)
                                                 : SizedMeanwhile(context, program, sinceNs);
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
