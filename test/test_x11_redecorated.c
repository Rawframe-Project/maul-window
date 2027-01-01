// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// An X11 window whose decoration is turned on or off while it is there, with
// the test doing what Mutter does then:
// - left higher by the frame it lost, or lower by the one it got, it has its
//   own size again;
// - never maximized, it keeps any other size that it is given with the frame,
//   as by one that tiles;
// - a mode asked for with the decoration waits until it is in its frame;
// - maximized that was asked for just before it, or that is beneath full screen
//   then, is asked for again where the window manager takes it away, and of
//   the way out of full screen and back the program hears nothing;
// - so it is where it is lost right after the frame, in whatever size;
// - of two modes asked for on that way the last is what it gets, and is
//   answered once it has it;
// - that way stays on the monitor which the window fills. Where maximized is
//   lost on it, it is gone once more, and not again under a window manager
//   that took maximized away both times;
// - asked back from maximized by the program, in a size and place that are not
//   its own, it has its own of both again;
// - brought back from maximized by the user, it stays as it is.
// Skipped (exit status 77) without Xvfb.

#include "test_harness.h"
#include "x11_manager.h"
#include "x11_set_monitor.h"

#include "maul-window/event.h"

#include <stdio.h>
#include <time.h>

#define WIDTH  320
#define HEIGHT 200
// Where the window is placed, a frame's title bar, and what a window manager
// makes of one that it takes for as large as the screen.
#define PLACE_X 400.0f
#define PLACE_Y 300.0f
#define TITLE   37
#define LARGE_W 1144
#define LARGE_H 678
// How long the mode is to wait for the frame here, and how long nothing is to
// happen: less and more than the library may still act in.
#define WAITS_NS 150000000ull
#define STAYS_NS 700000000ull

typedef enum Kind
{
    kindOff,
    kindOn,
    kindTiled,
    kindWaits,
    kindFirst,
    kindSmaller,
    kindBeneath,
    kindLeaves,
    kindSecond,
    kindTwice,
    kindAskedBack,
    kindUserBack,
    kindAlone,
    kindAgain,
    kindCount,
} Kind;

static const char* const s_kinds[kindCount] = {"turned off",
                                               "turned on",
                                               "tiled as it is framed",
                                               "waits for the frame",
                                               "asked before it",
                                               "left smaller than its own",
                                               "beneath full screen",
                                               "asked for on the way",
                                               "on a second monitor",
                                               "lost once more on the way",
                                               "asked back",
                                               "brought back by the user",
                                               "full screen takes maximized away",
                                               "and the next time"};

typedef enum Step
{
    stepShows,
    stepMaximized,
    stepFilled,
    stepMoved,
    stepChanged,
    stepFramed,
    stepEnds,
} Step;

typedef struct Program
{
    Manager manager;
    xcb_atom_t extents;
    mwinWindowId window;
    int kind;
    Step step;
    uint64_t stepNs;
    // What the program heard, or could ask for, that is not full screen.
    int between;
    bool asked;
    // The last of two requests on that way, and how often it was answered as
    // done with the window in that mode.
    mwinRequestId last;
    int answers;
    // Whether it is out of full screen now, and how often it went.
    bool out;
    int outs;
} Program;

// Whether the window is maximized and in full screen over that.
static bool IsBeneath(const Program* program)
{
    return program->kind == kindBeneath || program->kind == kindLeaves ||
           program->kind == kindSecond || program->kind == kindTwice ||
           program->kind == kindAlone || program->kind == kindAgain;
}

static void Begin(Program* program, Step step)
{
    program->step = step;
    program->stepNs = NowNs();
}

static mwinResult Create(mwinContext* context, Program* program)
{
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){(float)WIDTH, (float)HEIGHT};
    def.style = mwin_styleResizable | (program->kind == kindOff ? mwin_styleDecorated : 0);
    Begin(program, stepShows);
    mwinResult made = mwinCreateWindow(context, &def, &program->window, nullptr);
    return made != mwin_success
               ? made
               : mwinWindow_RequestPosition(context, program->window,
                                            (mwinPosition){PLACE_X, PLACE_Y}, nullptr);
}

static mwinResult Init(mwinContext* context, void* user)
{
    return Create(context, user);
}

// How high the window manager says that its frame is.
static void Frames(const Program* program, xcb_window_t window, uint32_t title)
{
    const uint32_t extents[4] = {0, 0, title, 0};
    xcb_change_property(program->manager.connection, XCB_PROP_MODE_REPLACE, window,
                        program->extents, XCB_ATOM_CARDINAL, 32, 4, extents);
}

static void SizeTo(const Program* program, xcb_window_t window, uint32_t width, uint32_t height)
{
    const uint32_t size[2] = {width, height};
    xcb_configure_window(program->manager.connection, window,
                         XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, size);
}

// Turns the decoration on or off, and has the window manager answer it.
static void Redecorate(mwinContext* context, Program* program, xcb_window_t window)
{
    const Manager* manager = &program->manager;
    bool on = program->kind != kindOff;
    if (program->kind == kindFirst || program->kind == kindSmaller)
    {
        CHECK(mwinWindow_RequestMode(context, program->window, mwin_modeMaximized, nullptr) ==
                  mwin_success,
              "maximized asked for before it");
    }
    Frames(program, window, on ? 0 : TITLE);
    // Read back, so that the X server has it before the program asks: it takes
    // the requests of two connections in any order.
    uint32_t extents[4] = {0};
    CHECK(Values(manager, window, program->extents, extents, 4) == 4, "the frame told");
    CHECK(mwinWindow_RequestStyle(context, program->window,
                                  mwin_styleResizable | (on ? mwin_styleDecorated : 0),
                                  nullptr) == mwin_success,
          "the decoration asked for");
    if (program->kind == kindWaits)
    {
        CHECK(mwinWindow_RequestMode(context, program->window, mwin_modeMaximized, nullptr) ==
                  mwin_success,
              "maximized asked for with it");
    }
}

// Goes on from a step that is over.
static void GoOn(mwinContext* context, Program* program, const mwinWindowState* state)
{
    const Manager* manager = &program->manager;
    xcb_window_t window = Handle(context, program->window);
    bool modes =
        program->kind == kindAskedBack || program->kind == kindUserBack || IsBeneath(program);
    bool on = program->kind != kindOff;
    if (program->step == stepShows && state->visible && state->position.x == PLACE_X &&
        state->position.y == PLACE_Y && NowNs() - program->stepNs > WAITS_NS)
    {
        if (modes)
        {
            CHECK(mwinWindow_RequestMode(context, program->window, mwin_modeMaximized, nullptr) ==
                      mwin_success,
                  "maximized");
            Begin(program, stepMaximized);
            return;
        }
        Redecorate(context, program, window);
        Begin(program, stepChanged);
    }
    else if (program->step == stepMaximized && state->mode == mwin_modeMaximized &&
             IsBeneath(program))
    {
        CHECK(mwinWindow_RequestMode(context, program->window, mwin_modeBorderlessFullscreen,
                                     nullptr) == mwin_success,
              "full screen");
        Begin(program, stepFilled);
    }
    else if (program->step == stepFilled && state->mode == mwin_modeBorderlessFullscreen &&
             program->kind == kindSecond)
    {
        const uint32_t beside[2] = {SCREEN_WIDTH, 0};
        xcb_configure_window(manager->connection, window, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y,
                             beside);
        xcb_flush(manager->connection);
        Begin(program, stepMoved);
    }
    else if ((program->step == stepMaximized && state->mode == mwin_modeMaximized) ||
             (program->step == stepFilled && state->mode == mwin_modeBorderlessFullscreen) ||
             (program->step == stepMoved && state->position.x == (float)SCREEN_WIDTH))
    {
        Redecorate(context, program, window);
        Begin(program, stepChanged);
    }
    else if ((program->step == stepChanged || program->step == stepFramed) &&
             NowNs() - program->stepNs > WAITS_NS)
    {
        CHECK(program->kind != kindWaits || !Has(manager, window, atomVertical),
              "no mode before the frame");
        if (program->step == stepChanged)
        {
            Frames(program, window, on ? TITLE : 0);
            if (on)
            {
                TellFramed(manager, window);
            }
        }
        if (program->step == stepChanged && program->kind == kindUserBack)
        {
            // A user sees the frame first.
            xcb_flush(manager->connection);
            Begin(program, stepFramed);
            return;
        }
        bool takes = program->kind == kindFirst || program->kind == kindSmaller ||
                     IsBeneath(program) || program->kind == kindUserBack;
        if (modes && !IsBeneath(program))
        {
            const uint32_t corner[2] = {0, TITLE};
            xcb_configure_window(manager->connection, window,
                                 XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, corner);
            SizeTo(program, window, LARGE_W, LARGE_H);
        }
        else if (program->kind != kindWaits && !IsBeneath(program))
        {
            bool smaller = program->kind == kindSmaller;
            bool tiled = program->kind == kindTiled;
            uint32_t height = on ? HEIGHT - TITLE : HEIGHT + TITLE;
            SizeTo(program, window, tiled ? LARGE_W : (smaller ? WIDTH - 17 : WIDTH),
                   tiled ? LARGE_H : (smaller ? HEIGHT - 11 : height));
        }
        if (IsBeneath(program) && program->kind != kindAlone && program->kind != kindAgain)
        {
            // Mutter, which is another than those: first its size, and then
            // the mode.
            SizeTo(program, window, WIDTH, HEIGHT);
        }
        if (takes)
        {
            Change(manager, window, manager->atoms[atomVertical], false);
            Change(manager, window, manager->atoms[atomHorizontal], false);
        }
        xcb_flush(manager->connection);
        CHECK(program->kind != kindAskedBack ||
                  mwinWindow_RequestMode(context, program->window, mwin_modeWindowed, nullptr) ==
                      mwin_success,
              "asked back");
        Begin(program, stepEnds);
    }
}

// How often a window is to go out of full screen and back.
static int OutsOf(int kind)
{
    return kind == kindAgain ? 0 : kind == kindAlone || kind == kindTwice ? 2 : 1;
}

// Whether the window ended as it is to.
static bool EndsRight(mwinContext* context, Program* program, const mwinWindowState* state)
{
    bool maximized = Has(&program->manager, Handle(context, program->window), atomVertical);
    if (program->kind == kindFirst || program->kind == kindSmaller)
    {
        return state->mode == mwin_modeMaximized && maximized;
    }
    if (IsBeneath(program) && program->kind != kindLeaves)
    {
        // Where it was as it filled the screen again. The X server's only
        // monitor has it there, whatever it was given.
        uint32_t place = AreaBefore(&program->manager, Handle(context, program->window))[0];
        bool second = program->kind == kindSecond;
        bool alone = program->kind == kindAlone || program->kind == kindAgain;
        return state->mode == mwin_modeBorderlessFullscreen && maximized != alone &&
               (second || program->between == 0) && (place >= SCREEN_WIDTH) == second &&
               program->outs == OutsOf(program->kind);
    }
    if (program->kind == kindWaits)
    {
        return state->mode == mwin_modeMaximized;
    }
    if (program->kind == kindLeaves && (program->answers != 1 || maximized))
    {
        return false;
    }
    bool stays = program->kind == kindUserBack;
    bool large = stays || program->kind == kindTiled;
    bool sized = state->size.width == (large ? (float)LARGE_W : (float)WIDTH) &&
                 state->size.height == (large ? (float)LARGE_H : (float)HEIGHT);
    bool placed = state->position.x == (stays ? 0.0f : PLACE_X) &&
                  state->position.y == (stays ? (float)TITLE : PLACE_Y);
    return state->mode == mwin_modeWindowed && sized && placed;
}

// Counts what the program hears of a way out of full screen and back, and
// looks at the answer to what it asked for there.
static void Hear(mwinContext* context, Program* program, const mwinEvent* event)
{
    bool mode = event->kind == mwin_eventModeChanged;
    bool place = event->kind == mwin_eventResized || event->kind == mwin_eventMoved;
    program->between += program->step == stepEnds && (mode || place);
    if (program->asked && event->kind == mwin_eventRequestCompleted &&
        event->data.completion.request.index1 == program->last.index1 &&
        event->data.completion.request.generation == program->last.generation)
    {
        mwinWindowState state = {0};
        bool right = mwinWindow_GetState(context, program->window, &state) == mwin_success &&
                     event->data.completion.outcome == mwin_outcomeDone &&
                     state.mode == mwin_modeWindowed &&
                     !Has(&program->manager, Handle(context, program->window), atomFullscreen);
        program->answers += right ? 1 : 100;
    }
}

// Has the window manager do one thing a frame on that way, and looks at what
// the program could ask for; or the program asks for another mode there.
static void Between(mwinContext* context, Program* program, const mwinWindowState* state)
{
    (void)ManageSome(&program->manager, 1);
    program->between += state->mode != mwin_modeBorderlessFullscreen ||
                        state->size.width != (float)SCREEN_WIDTH ||
                        state->size.height != (float)SCREEN_HEIGHT;
    Manager* manager = &program->manager;
    xcb_window_t window = Handle(context, program->window);
    bool out = !Has(manager, window, atomFullscreen);
    program->outs += out && !program->out;
    if (!out && program->out &&
        (program->kind == kindAlone || (program->kind == kindTwice && program->outs == 1)))
    {
        Change(manager, window, manager->atoms[atomVertical], false);
        Change(manager, window, manager->atoms[atomHorizontal], false);
        xcb_flush(manager->connection);
        // Read back, so that the library finds both done.
        (void)Has(manager, window, atomVertical);
    }
    program->out = out;
    if (program->kind == kindLeaves && out && !program->asked)
    {
        program->asked = true;
        CHECK(mwinWindow_RequestMode(context, program->window, mwin_modeMaximized, nullptr) ==
                      mwin_success &&
                  mwinWindow_RequestMode(context, program->window, mwin_modeWindowed,
                                         &program->last) == mwin_success,
              "two modes asked for on the way");
    }
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        Hear(context, program, &event);
    }
    mwinWindowState state = {0};
    (void)!mwinWindow_GetState(context, program->window, &state);
    if (program->step == stepEnds && IsBeneath(program))
    {
        Between(context, program, &state);
    }
    else
    {
        (void)Manage(&program->manager);
    }
    GoOn(context, program, &state);
    bool ended = program->step == stepEnds && NowNs() - program->stepNs > STAYS_NS;
    bool late = NowNs() - program->stepNs > STEP_NS;
    if (ended || late)
    {
        bool right = ended && EndsRight(context, program, &state);
        if (!right)
        {
            (void)printf("WRONG: %s, step %d: mode %d, at %.0f %.0f, %.0f by %.0f, %d between, out "
                         "%d times\n",
                         s_kinds[program->kind], (int)program->step, (int)state.mode,
                         (double)state.position.x, (double)state.position.y,
                         (double)state.size.width, (double)state.size.height, program->between,
                         program->outs);
        }
        CHECK(right, s_kinds[program->kind]);
        CHECK(mwinDestroyWindow(context, program->window) == mwin_success, "closed");
        program->kind += 1;
        program->between = 0;
        program->asked = false;
        program->answers = 0;
        program->out = false;
        program->outs = 0;
        if (program->kind == kindCount)
        {
            return mwin_frameStop;
        }
        CHECK(Create(context, program) == mwin_success, "the next window");
    }
    struct timespec pause = {0, 1000000};
    // hygiene: yields between frames; the wait ends on a report, within the deadline
    (void)nanosleep(&pause, nullptr);
    return mwin_frameContinue;
}

int main(void)
{
    static Program program;
    ManagerStart(&program.manager, 0, nullptr);
    program.extents = Intern(program.manager.connection, "_NET_FRAME_EXTENTS");
    SetMonitor(program.manager.connection, program.manager.root,
               Intern(program.manager.connection, "MAUL-TEST-SECOND"), SCREEN_WIDTH, SCREEN_WIDTH,
               SCREEN_HEIGHT);
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success && program.kind == kindCount, "every case");
    ManagerStop(&program.manager);
    return s_failures == 0 ? 0 : 1;
}
