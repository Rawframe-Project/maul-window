// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Every pair of what a window manager is asked for an X11 window (the
// backend's own list, x11_ask.h), in one frame: shown, hidden, each mode,
// always on top and no longer, placed, sized and focused. What was asked
// last is what holds, by the window manager's reading and the window's
// state, and still once the window is shown, if it was hidden at the end;
// every request is done or superseded. Asked of a window that shows, in each
// mode, of one that is hidden, and in the frame that makes it, visible or
// hidden and in each mode. Some again with a frame after the asking that
// takes longer than a window manager is given, some of a minimized window
// that the window manager does not bring back, and those of a window made
// maximized where it shows windowed first, as under Mutter.
// Last the window manager quits: a window hidden and shown waits for it
// once and no more.
// The window manager is x11_manager.h's, or the one that runs with the
// argument "running". By itself the test takes the pairs of a windowed
// window and each ask of the others; with "all" every pair of each.
// Skipped (exit status 77) without Xvfb.

#include "test_harness.h"
#include "x11_ask.h"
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
    askFocus,
    askCount,
} Ask;

static const char* const s_asks[askCount] = {"windowed", "fullscreen", "minimized", "maximized",
                                             "show",     "hide",       "above",     "not above",
                                             "place",    "size",       "focus"};

// The asks that are an ask of the backend's: every one in the table comes
// from here, and a new one of the backend's does not build without its own.
static int AsksOf(mwinX11Ask ask, Ask asks[4])
{
    switch (ask)
    {
    case mwin_x11AskHide:
        asks[0] = askHide;
        return 1;
    case mwin_x11AskPlace:
        asks[0] = askPlace;
        return 1;
    case mwin_x11AskSize:
        asks[0] = askSize;
        return 1;
    case mwin_x11AskShow:
        asks[0] = askShow;
        return 1;
    case mwin_x11AskAbove:
        asks[0] = askAbove;
        asks[1] = askNotAbove;
        return 2;
    case mwin_x11AskMode:
        asks[0] = askWindowed;
        asks[1] = askFullscreen;
        asks[2] = askMinimized;
        asks[3] = askMaximized;
        return 4;
    case mwin_x11AskFocus:
        asks[0] = askFocus;
        return 1;
    case mwin_x11AskCount:
        break;
    }
    return 0;
}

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
#define START_COUNT   (int)(sizeof(s_starts) / sizeof(s_starts[0]))
#define MINIMIZED_ONE 3
#define MAXIMIZED_NEW 8

// Two asks of a window in one frame, or one asked alone when they are the
// same.
typedef struct Round
{
    int start;
    Ask first;
    Ask second;
    // The frame after them is slower than a window manager is given.
    bool slow;
    // The window manager brings no minimized window back.
    bool deaf;
    // It says that it took a window only once it is mapped.
    bool mapsFirst;
    // It takes maximized away as it takes the window.
    bool likeMutter;
} Round;

#define MAX_ROUNDS 4000

// What is to hold.
typedef struct Wanted
{
    bool visible;
    mwinWindowMode mode;
    bool above;
    bool placed;
    bool sized;
    bool focused;
    // How many requests are to be denied.
    int denied;
    // The mode a minimized window comes back in for the keyboard.
    mwinWindowMode beneath;
    // It came back for it since it was made.
    bool cameBack;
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
    Round rounds[MAX_ROUNDS];
    int roundCount;
    int round;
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
    int denied;
    int checked;
    int wrong;
    bool done;
} Program;

static const Round* RoundOf(const Program* program)
{
    return &program->rounds[program->round];
}

static void Add(Program* program, Round round)
{
    if (program->roundCount < MAX_ROUNDS)
    {
        program->rounds[program->roundCount] = round;
    }
    program->roundCount += 1;
}

// Lists the rounds: every pair of asks where they are wanted and else each
// ask alone; then those before a slow frame, and of a minimized window that
// is not brought back.
static void ListRounds(Program* program, bool all)
{
    Ask asks[askCount + 4];
    int count = 0;
    for (int i = 0; i < mwin_x11AskCount; i++)
    {
        count += AsksOf((mwinX11Ask)i, asks + count);
    }
    CHECK(count == askCount, "every ask is one of the backend's");
    for (int start = 0; start < START_COUNT; start++)
    {
        for (int i = 0; i < count * count; i++)
        {
            Ask first = asks[i / count];
            Ask second = asks[i % count];
            if (all || s_starts[start].pairs || first == second)
            {
                Round round = {.start = start, .first = first, .second = second};
                Add(program, round);
                round.mapsFirst = true;
                if (!program->manager.runs)
                {
                    Add(program, round);
                }
            }
        }
    }
    static const Round slow[] = {
        {.start = 0, .first = askHide, .second = askShow, .slow = true},
        {.start = 8, .first = askWindowed, .second = askWindowed, .slow = true},
        {.start = 8, .first = askHide, .second = askShow, .slow = true},
        {.start = 7, .first = askWindowed, .second = askWindowed, .slow = true},
    };
    for (size_t i = 0; i < sizeof(slow) / sizeof(slow[0]); i++)
    {
        Add(program, slow[i]);
    }
    for (int i = 0; i < count && !program->manager.runs; i++)
    {
        Round round = {
            .start = MINIMIZED_ONE, .first = askWindowed, .second = asks[i], .deaf = true};
        Add(program, round);
        if (all && asks[i] != askWindowed)
        {
            round.first = asks[i];
            round.second = askWindowed;
            Add(program, round);
        }
    }
    for (int i = 0; i < count * count && !program->manager.runs; i++)
    {
        Ask first = asks[i / count];
        Ask second = asks[i % count];
        if (all || first == askMinimized || second == askMinimized)
        {
            Add(program,
                (Round){
                    .start = MAXIMIZED_NEW, .first = first, .second = second, .likeMutter = true});
        }
    }
    CHECK(program->roundCount <= MAX_ROUNDS, "room for the rounds");
}

// A minimized window that is given the keyboard comes back for it.
static void ComeBack(Program* program)
{
    Wanted* wanted = &program->wanted;
    if (wanted->visible && wanted->focused && wanted->mode == mwin_modeMinimized &&
        !program->manager.deaf)
    {
        wanted->mode = wanted->beneath;
        wanted->cameBack = true;
    }
}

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
        if (!wanted->visible && wanted->cameBack && s_starts[RoundOf(program)->start].made)
        {
            // Hidden before a window manager had it, it was given none.
            wanted->mode = mwin_modeMinimized;
        }
        // A hidden window lost the keyboard.
        wanted->focused = wanted->focused && wanted->visible;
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
    case askFocus:
        wanted->focused = true;
        asked = mwinWindow_RequestFocus(context, id, nullptr);
        break;
    default:
        if (ask == askMinimized)
        {
            // Nor has a minimized one it. A hidden one keeps no other mode.
            wanted->focused = false;
            wanted->beneath = !wanted->visible                     ? mwin_modeWindowed
                              : wanted->mode != mwin_modeMinimized ? wanted->mode
                                                                   : wanted->beneath;
        }
        wanted->mode = (mwinWindowMode)ask;
        asked = mwinWindow_RequestMode(context, id, wanted->mode, nullptr);
        break;
    }
    CHECK(asked == mwin_success, "asked for");
    program->asked += 1;
    ComeBack(program);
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
    const Round* round = RoundOf(program);
    program->manager.deaf = round->deaf;
    AskFor(context, program, round->first);
    if (round->second != round->first)
    {
        AskFor(context, program, round->second);
    }
    Wanted* wanted = &program->wanted;
    if (round->deaf && wanted->visible && wanted->mode != mwin_modeMinimized)
    {
        // It stays minimized, and only that is denied.
        wanted->mode = mwin_modeMinimized;
        wanted->denied = 1;
    }
    Restart(program, phaseAsked);
    if (round->slow)
    {
        struct timespec pause = {0, SLOW_NS};
        // hygiene: the slow frame itself, not a wait for anything
        (void)nanosleep(&pause, nullptr);
        program->startNs = NowNs();
    }
}

static void Create(mwinContext* context, Program* program)
{
    const Start* start = &s_starts[RoundOf(program)->start];
    program->manager.mapsFirst = RoundOf(program)->mapsFirst;
    program->manager.likeMutter = RoundOf(program)->likeMutter;
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){(float)WIDTH, (float)HEIGHT};
    def.mode = start->mode;
    def.visible = start->visible;
    program->wanted =
        (Wanted){.visible = start->visible, .mode = start->mode, .beneath = mwin_modeWindowed};
    program->asked = 1;
    program->answered = 0;
    program->denied = 0;
    CHECK(mwinCreateWindow(context, &def, &program->window, nullptr) == mwin_success, "made");
    Restart(program, phaseStart);
    if (start->made)
    {
        AskPair(context, program);
    }
}

// Whether the window has the keyboard as wanted: the test's own window
// manager was asked to give it, and one that runs gave it.
static bool HasFocus(const Program* program, xcb_window_t window)
{
    const Manager* manager = &program->manager;
    const Wanted* wanted = &program->wanted;
    if (!manager->runs)
    {
        return (manager->focused == window) == wanted->focused;
    }
    uint32_t active[1] = {0};
    (void)Values(manager, manager->root, manager->atoms[atomActive], active, 1);
    return !wanted->focused || wanted->mode == mwin_modeMinimized || active[0] == window;
}

// Whether the window is where and as large as wanted: beneath any mode by
// the test's own window manager, and windowed by one that runs.
static bool IsInPlace(Program* program, const mwinWindowState* state, xcb_window_t window)
{
    const Round* round = RoundOf(program);
    Manager* manager = &program->manager;
    const Wanted* wanted = &program->wanted;
    mwinWindowMode made = s_starts[round->start].mode;
    bool full = made == mwin_modeMaximized || made == mwin_modeBorderlessFullscreen;
    bool hidden = round->first == askHide || round->second == askHide;
    if (!manager->runs)
    {
        static const uint32_t place[2] = {(uint32_t)PLACE, (uint32_t)PLACE};
        static const uint32_t size[2] = {NEXT_WIDTH, NEXT_HEIGHT};
        static const uint32_t own[2] = {WIDTH, HEIGHT};
        const Start* start = &s_starts[round->start];
        bool settled = !start->made && start->visible && made != mwin_modeMinimized;
        bool shown = start->visible || round->first == askShow;
        if (round->mapsFirst && ((made == mwin_modeBorderlessFullscreen && shown) ||
                                 (settled && round->first == askFullscreen)))
        {
            // Fullscreen before the place or size came, which it does not hear.
            return true;
        }
        static const uint32_t anew[2] = {OWN_PLACE, OWN_PLACE};
        // One hidden while it fills the screen is placed anew as it shows, and
        // one that was minimized first was never placed.
        bool filled = full && !start->made && round->second == askHide;
        bool placed = wanted->placed && !filled;
        bool never = made == mwin_modeMinimized || round->first == askMinimized ||
                     round->second == askMinimized;
        const uint32_t* its = placed ? place : (never ? nullptr : anew);
        return HasOwn(manager, window, its, wanted->sized ? size : own);
    }
    // Icewm takes the size it gives a window that first shows maximized or
    // fullscreen for the window's own, and only one that was hidden since has
    // its size back from the library.
    bool sizeLost = IsManager(manager, "IceWM") && full && !hidden;
    if (wanted->mode == mwin_modeWindowed && !sizeLost && state->size.width >= (float)SCREEN_WIDTH)
    {
        // As large as the screen is not windowed.
        return false;
    }
    // A window manager that runs places and sizes a window in another mode as
    // it sees fit, and may take what is asked for in one for its own.
    bool own = wanted->mode == mwin_modeWindowed && made == mwin_modeWindowed &&
               round->first >= askShow && round->second >= askShow;
    bool placed = state->position.x >= PLACE && state->position.x <= PLACE + FRAME &&
                  state->position.y >= PLACE && state->position.y <= PLACE + FRAME;
    bool sized = state->size.width == (float)NEXT_WIDTH && state->size.height == (float)NEXT_HEIGHT;
    return !own || ((!wanted->placed || placed) && (!wanted->sized || sized));
}

// Whether the window is as wanted, by the window manager and by its state.
static bool Holds(mwinContext* context, Program* program)
{
    const Manager* manager = &program->manager;
    mwinWindowMode made = s_starts[RoundOf(program)->start].mode;
    const Wanted wanted = program->wanted;
    mwinWindowState state = {0};
    if (mwinWindow_GetState(context, program->window, &state) != mwin_success || !state.created)
    {
        return false;
    }
    xcb_window_t window = Handle(context, program->window);
    bool minimized = wanted.visible && wanted.mode == mwin_modeMinimized;
    // Metacity frames a fullscreen window as it leaves that mode, and one
    // minimized in between it leaves mapped inside a frame it unmapped.
    bool leftMapped =
        IsManager(manager, "Metacity") && minimized && made == mwin_modeBorderlessFullscreen;
    if (state.mode != wanted.mode ||
        (!leftMapped && state.visible != (wanted.visible && !minimized)))
    {
        return false;
    }
    if (!wanted.visible)
    {
        return StateOf(manager, window) == stateWithdrawn && !Mapped(manager, window);
    }
    if (!Given(manager, window, wanted.mode) || !HasFocus(program, window))
    {
        return false;
    }
    // A window manager may lift a fullscreen window without the state, and
    // hear nothing of it, minimized or not.
    bool lifted = manager->runs && (wanted.mode == mwin_modeBorderlessFullscreen ||
                                    (minimized && made == mwin_modeBorderlessFullscreen));
    if (!lifted && Has(manager, window, atomAbove) != wanted.above)
    {
        return false;
    }
    return IsInPlace(program, &state, window);
}

static void Report(mwinContext* context, const Program* program)
{
    static const char* const phases[] = {"at the start", "asked", "shown at last", "quit", "quit"};
    static const char* const modes[] = {"windowed", "fullscreen", "minimized", "maximized"};
    const Round* round = RoundOf(program);
    const Start* start = &s_starts[round->start];
    const Manager* manager = &program->manager;
    xcb_window_t window = Handle(context, program->window);
    mwinWindowState state = {0};
    (void)!mwinWindow_GetState(context, program->window, &state);
    (void)printf("WRONG: %s %s%s, %s then %s%s, %s: mode %d, visible %d, at %d %d, size %d, denied "
                 "%d, answered %d of %d; by the window manager state %u, maximized %d, "
                 "fullscreen %d, hidden %d, above %d, asked for the keyboard %d\n",
                 start->made ? "made" : "one", start->visible ? "" : "hidden ", modes[start->mode],
                 s_asks[round->first], s_asks[round->second],
                 round->slow         ? " (slow frame)"
                 : round->deaf       ? " (not brought back)"
                 : round->mapsFirst  ? " (mapped first)"
                 : round->likeMutter ? " (shown windowed first)"
                                     : "",
                 phases[program->phase], (int)state.mode, state.visible, (int)state.position.x,
                 (int)state.position.y, (int)state.size.width, program->denied, program->answered,
                 program->asked, (unsigned)StateOf(manager, window),
                 Has(manager, window, atomVertical), Has(manager, window, atomFullscreen),
                 Has(manager, window, atomHidden), Has(manager, window, atomAbove),
                 manager->focused == window);
}

// The next round; after the last the window manager quits.
static void Next(mwinContext* context, Program* program)
{
    CHECK(mwinDestroyWindow(context, program->window) == mwin_success, "destroy");
    program->manager.deaf = false;
    program->round += 1;
    if (program->round == program->roundCount)
    {
        program->round = 0;
        program->quits = program->manager.runs ? 0 : 1;
        program->done = program->manager.runs;
    }
    if (!program->done)
    {
        Create(context, program);
    }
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
            program->denied += event.data.completion.outcome != mwin_outcomeDone &&
                               event.data.completion.outcome != mwin_outcomeSuperseded;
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
        bool right = program->denied == program->wanted.denied &&
                     program->answered >= program->asked && Holds(context, program);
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
    static Program program;
    bool all = false;
    for (int i = 1; i < argc; i++)
    {
        all = all || strcmp(argv[i], "all") == 0;
    }
    ManagerStart(&program.manager, argc, argv);
    ListRounds(&program, all);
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
