// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Every pair of what an X11 window can be asked in one frame: shown, hidden,
// each mode, always on top and no longer, placed and sized. What was asked
// last is what holds, by the window manager's reading and the window's
// state, and still once the window is shown, if it was hidden at the end;
// every request is done or superseded. Asked of a window that shows, in each
// mode, of one that is hidden, and in the frame that makes it, visible or
// hidden and in each mode. Some again with a frame after the asking that
// takes longer than a window manager is given.
// Last the window manager quits: a window hidden and shown waits for it
// once and no more.
// The window manager is x11_manager.h's, or the one that runs with the
// argument "running". By itself the test takes the pairs of a windowed
// window and each ask of the others; with "all" every pair of each.
// Skipped (exit status 77) without Xvfb.

#include "test_harness.h"
#include "x11_manager.h"

#include "maul-window/event.h"

#include <stdio.h>
#include <time.h>

#define WIDTH       320
#define HEIGHT      200
#define NEXT_WIDTH  400
#define NEXT_HEIGHT 260
// Where a window is placed, and how far a frame may move its client area.
#define PLACE 300.0f
#define FRAME 60.0f
// How long a frame takes that is slower than a window manager is given.
#define SLOW_NS 700000000

typedef enum Ask
{
    askWindowed = mwin_modeWindowed,
    askFullscreen = mwin_modeBorderlessFullscreen,
    askMinimized = mwin_modeMinimized,
    askMaximized = mwin_modeMaximized,
    askShow,
    askHide,
    askAbove,
    askNotAbove,
    askPlace,
    askSize,
    askCount,
} Ask;

static const char* const s_asks[askCount] = {"windowed", "fullscreen", "minimized", "maximized",
                                             "show",     "hide",       "above",     "not above",
                                             "place",    "size"};

// How a window is when it is asked: made in the same frame, or before.
typedef struct Start
{
    mwinWindowMode mode;
    bool visible;
    bool made;
    // Every pair of asks, not each ask alone.
    bool pairs;
} Start;

static const Start s_starts[] = {
    {mwin_modeWindowed, true, false, true},
    {mwin_modeWindowed, false, false, true},
    {mwin_modeWindowed, true, true, true},
    {mwin_modeMinimized, true, false, true},
    {mwin_modeMaximized, true, false, false},
    {mwin_modeBorderlessFullscreen, true, false, false},
    {mwin_modeWindowed, false, true, false},
    {mwin_modeMinimized, true, true, false},
    {mwin_modeMaximized, true, true, false},
    {mwin_modeBorderlessFullscreen, true, true, false},
    {mwin_modeMinimized, false, true, false},
    {mwin_modeMaximized, false, true, false},
    {mwin_modeBorderlessFullscreen, false, true, false},
};
#define START_COUNT (sizeof(s_starts) / sizeof(s_starts[0]))

// What is to hold.
typedef struct Wanted
{
    bool visible;
    mwinWindowMode mode;
    bool above;
    bool placed;
    bool sized;
} Wanted;

typedef enum Phase
{
    phaseStart,
    phaseAsked,
    phaseShown,
    phaseGone,
    phaseHiddenGone,
} Phase;

typedef struct Program
{
    Manager manager;
    bool all;
    size_t start;
    int first;
    int second;
    // The slow ones again, after all: an index into s_slow, or -1.
    int slow;
    Phase phase;
    int quits;
    uint64_t startNs;
    // Since when nothing has happened, and the frames without.
    uint64_t quietNs;
    int quiet;
    mwinWindowId window;
    Wanted wanted;
    int asked;
    int answered;
    bool denied;
    int checked;
    int wrong;
    bool done;
} Program;

// The pairs asked again before a slow frame.
typedef struct Slow
{
    size_t start;
    int first;
    int second;
} Slow;

static const Slow s_slow[] = {
    {0, askHide, askShow},
    {8, askWindowed, askWindowed},
    {8, askHide, askShow},
    {7, askWindowed, askWindowed},
};
#define SLOW_COUNT (int)(sizeof(s_slow) / sizeof(s_slow[0]))

static void AskFor(mwinContext* context, Program* program, int ask)
{
    mwinWindowId id = program->window;
    Wanted* wanted = &program->wanted;
    mwinWindowStyle style = mwinDefaultWindowDef().style;
    mwinResult asked = mwin_success;
    switch (ask)
    {
    case askShow:
    case askHide:
        wanted->visible = ask == askShow;
        asked = mwinWindow_RequestVisible(context, id, wanted->visible, nullptr);
        break;
    case askAbove:
    case askNotAbove:
        wanted->above = ask == askAbove;
        asked = mwinWindow_RequestStyle(
            context, id, wanted->above ? style | mwin_styleAlwaysOnTop : style, nullptr);
        break;
    case askPlace:
        wanted->placed = true;
        asked = mwinWindow_RequestPosition(context, id, (mwinPosition){PLACE, PLACE}, nullptr);
        break;
    case askSize:
        wanted->sized = true;
        asked = mwinWindow_RequestSize(context, id,
                                       (mwinSize){(float)NEXT_WIDTH, (float)NEXT_HEIGHT}, nullptr);
        break;
    default:
        wanted->mode = (mwinWindowMode)ask;
        asked = mwinWindow_RequestMode(context, id, wanted->mode, nullptr);
        break;
    }
    CHECK(asked == mwin_success, "asked for");
    program->asked += 1;
}

static void Restart(Program* program, Phase phase)
{
    program->phase = phase;
    program->startNs = NowNs();
    program->quietNs = program->startNs;
    program->quiet = 0;
}

static void AskPair(mwinContext* context, Program* program)
{
    AskFor(context, program, program->first);
    if (program->second != program->first)
    {
        AskFor(context, program, program->second);
    }
    Restart(program, phaseAsked);
    if (program->slow >= 0)
    {
        struct timespec pause = {0, SLOW_NS};
        // hygiene: the slow frame itself, not a wait for anything
        (void)nanosleep(&pause, nullptr);
        program->startNs = NowNs();
    }
}

static void Create(mwinContext* context, Program* program)
{
    const Start* start = &s_starts[program->start];
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){(float)WIDTH, (float)HEIGHT};
    def.mode = start->mode;
    def.visible = start->visible;
    program->wanted = (Wanted){.visible = start->visible, .mode = start->mode};
    program->asked = 1;
    program->answered = 0;
    program->denied = false;
    CHECK(mwinCreateWindow(context, &def, &program->window, nullptr) == mwin_success, "made");
    Restart(program, phaseStart);
    if (start->made)
    {
        AskPair(context, program);
    }
}

// Whether the window is as wanted, by the window manager and by its state.
static bool Holds(mwinContext* context, const Program* program)
{
    const Manager* manager = &program->manager;
    const Wanted* wanted = &program->wanted;
    mwinWindowState state = {0};
    if (mwinWindow_GetState(context, program->window, &state) != mwin_success || !state.created)
    {
        return false;
    }
    xcb_window_t window = Handle(context, program->window);
    const Start* start = &s_starts[program->start];
    bool screenSized =
        start->mode == mwin_modeMaximized || start->mode == mwin_modeBorderlessFullscreen;
    bool minimized = wanted->visible && wanted->mode == mwin_modeMinimized;
    // Metacity frames a fullscreen window as it leaves that mode, and one
    // minimized in between it leaves mapped inside a frame it unmapped.
    bool leftMapped = manager->runs && minimized && screenSized;
    if (state.mode != wanted->mode ||
        (!leftMapped && state.visible != (wanted->visible && !minimized)))
    {
        return false;
    }
    if (!wanted->visible)
    {
        return StateOf(manager, window) == stateWithdrawn && !Mapped(manager, window);
    }
    if (!Given(manager, window, wanted->mode))
    {
        return false;
    }
    // A window manager may lift a fullscreen window without the state, and
    // hear nothing of it, minimized or not.
    bool lifted = wanted->mode == mwin_modeBorderlessFullscreen ||
                  (minimized && start->mode == mwin_modeBorderlessFullscreen);
    if (!lifted && Has(manager, window, atomAbove) != wanted->above)
    {
        return false;
    }
    // As large as the screen is not windowed. Icewm takes the size it gives a
    // window that first shows maximized or fullscreen for the window's own,
    // and only one that was hidden since has its size back from the library.
    bool hidden = program->first == askHide || program->second == askHide;
    bool sizeLost = manager->runs && screenSized && !hidden;
    if (wanted->mode == mwin_modeWindowed && !sizeLost && state.size.width >= (float)SCREEN_WIDTH)
    {
        return false;
    }
    // A window manager places and sizes a window in another mode as it sees
    // fit, and may take what is asked for in one for its own.
    bool own = wanted->mode == mwin_modeWindowed && start->mode == mwin_modeWindowed &&
               program->first >= askShow && program->second >= askShow;
    bool placed = state.position.x >= PLACE && state.position.x <= PLACE + FRAME &&
                  state.position.y >= PLACE && state.position.y <= PLACE + FRAME;
    bool sized = state.size.width == (float)NEXT_WIDTH && state.size.height == (float)NEXT_HEIGHT;
    return !own || ((!wanted->placed || placed) && (!wanted->sized || sized));
}

static void Report(mwinContext* context, const Program* program)
{
    static const char* const phases[] = {"at the start", "asked", "shown at last", "quit", "quit"};
    static const char* const modes[] = {"windowed", "fullscreen", "minimized", "maximized"};
    const Start* start = &s_starts[program->start];
    const Manager* manager = &program->manager;
    xcb_window_t window = Handle(context, program->window);
    mwinWindowState state = {0};
    (void)!mwinWindow_GetState(context, program->window, &state);
    (void)printf("WRONG: %s %s%s, %s then %s%s, %s: mode %d, visible %d, at %d %d, size %d, denied "
                 "%d, answered %d of %d; by the window manager state %u, maximized %d, "
                 "fullscreen %d, hidden %d, above %d\n",
                 start->made ? "made" : "one", start->visible ? "" : "hidden ", modes[start->mode],
                 s_asks[program->first], s_asks[program->second],
                 program->slow >= 0 ? " (slow frame)" : "", phases[program->phase], (int)state.mode,
                 state.visible, (int)state.position.x, (int)state.position.y, (int)state.size.width,
                 program->denied, program->answered, program->asked,
                 (unsigned)StateOf(manager, window), Has(manager, window, atomVertical),
                 Has(manager, window, atomFullscreen), Has(manager, window, atomHidden),
                 Has(manager, window, atomAbove));
}

// The next pair; after the last the slow ones, and then the window manager
// quits.
static void Next(mwinContext* context, Program* program)
{
    CHECK(mwinDestroyWindow(context, program->window) == mwin_success, "destroy");
    const Start* start = &s_starts[program->start];
    bool pairs = program->all || start->pairs;
    if (program->slow < 0)
    {
        program->second += pairs ? 1 : askCount;
        if (program->second >= askCount)
        {
            program->first += 1;
            program->second = pairs ? 0 : program->first;
        }
        if (program->first == askCount)
        {
            program->start += 1;
            program->first = 0;
            program->second = 0;
        }
    }
    if (program->start == START_COUNT || program->slow >= 0)
    {
        program->slow += 1;
        if (program->slow == SLOW_COUNT)
        {
            program->slow = -1;
            program->start = 0;
            program->quits = program->manager.runs ? 0 : 1;
            program->done = program->manager.runs;
            if (program->done)
            {
                return;
            }
        }
        else
        {
            program->start = s_slow[program->slow].start;
            program->first = s_slow[program->slow].first;
            program->second = s_slow[program->slow].second;
        }
    }
    Create(context, program);
}

// The test's window manager quits, leaving its name behind.
static void Quit(Program* program)
{
    const uint32_t none = XCB_EVENT_MASK_NO_EVENT;
    xcb_change_window_attributes(program->manager.connection, program->manager.root,
                                 XCB_CW_EVENT_MASK, &none);
    xcb_destroy_window(program->manager.connection, program->manager.check);
    xcb_flush(program->manager.connection);
}

// Hides and shows the window under no window manager any more, twice: the
// second time it shows without a wait.
static bool AfterQuit(mwinContext* context, Program* program)
{
    mwinWindowState state = {0};
    (void)!mwinWindow_GetState(context, program->window, &state);
    bool shown = program->phase == phaseGone;
    if (state.visible != shown)
    {
        return NowNs() - program->startNs < STEP_NS;
    }
    if (shown && program->quits == 3)
    {
        CHECK(NowNs() - program->startNs < STEP_NS / 10, "shown again without a wait");
        return false;
    }
    program->quits += shown;
    CHECK(mwinWindow_RequestVisible(context, program->window, !shown, nullptr) == mwin_success,
          "hidden and shown");
    Restart(program, shown ? phaseHiddenGone : phaseGone);
    return true;
}

static void Advance(mwinContext* context, Program* program, bool holds)
{
    if (!holds)
    {
        Report(context, program);
        program->wrong += 1;
    }
    program->checked += 1;
    if (!holds && !program->manager.runs)
    {
        // Every later one might take as long.
        program->done = true;
    }
    else if (program->quits > 0)
    {
        Quit(program);
        Restart(program, phaseGone);
    }
    else if (holds && program->phase == phaseStart)
    {
        AskPair(context, program);
    }
    else if (holds && !program->wanted.visible)
    {
        AskFor(context, program, askShow);
        Restart(program, phaseShown);
    }
    else
    {
        Next(context, program);
    }
}

static mwinResult Init(mwinContext* context, void* user)
{
    Create(context, user);
    return mwin_success;
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    int happened = 0;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        happened += 1;
        if (event.kind == mwin_eventRequestCompleted)
        {
            program->answered += 1;
            program->denied =
                program->denied || (event.data.completion.outcome != mwin_outcomeDone &&
                                    event.data.completion.outcome != mwin_outcomeSuperseded);
        }
    }
    if (program->phase >= phaseGone)
    {
        bool goes = AfterQuit(context, program);
        CHECK(goes || program->quits == 3, "a window shown after the window manager quit");
        program->done = !goes;
    }
    else
    {
        happened += program->manager.runs ? 0 : Manage(&program->manager);
        uint64_t now = NowNs();
        program->quiet = happened > 0 ? 0 : program->quiet + 1;
        program->quietNs = happened > 0 ? now : program->quietNs;
        // What holds is to hold once nothing more comes: the test's own
        // window manager is through in a frame, one that runs may take a
        // while.
        bool still =
            program->manager.runs ? now - program->quietNs > STEP_NS / 60 : program->quiet >= 4;
        bool right =
            !program->denied && program->answered >= program->asked && Holds(context, program);
        bool late = now - program->startNs > STEP_NS;
        if ((right && still) || late)
        {
            Advance(context, program, right);
        }
    }
    struct timespec pause = {0, 100000};
    // hygiene: yields between frames; the wait ends on a report, within the deadline
    (void)nanosleep(&pause, nullptr);
    return program->done ? mwin_frameStop : mwin_frameContinue;
}

int main(int argc, char** argv)
{
    static Program program = {.slow = -1};
    for (int i = 1; i < argc; i++)
    {
        program.all = program.all || strcmp(argv[i], "all") == 0;
    }
    ManagerStart(&program.manager, argc, argv);
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success && program.done, "the program runs");
    (void)printf("%d checked, %d wrong\n", program.checked, program.wrong);
    CHECK(program.wrong == 0, "what was asked last holds");
    ManagerStop(&program.manager);
    return s_failures == 0 ? 0 : 1;
}
