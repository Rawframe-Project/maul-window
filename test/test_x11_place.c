// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Where an X11 window is, decorated and not, by the window manager and by
// the program's own state: where it was asked to be, with its content, not
// its frame; there again, in its own size, once it was hidden and shown,
// once it was hidden as it left fullscreen, and once the user made it
// fullscreen just as the program hid it; but where another program put it
// while it was hidden. And one that another program made
// as large as the screen, windowed, stays so.
// The window manager is x11_manager.h's, or the one that runs with the
// argument "running".
// Skipped (exit status 77) without Xvfb.

#include "test_harness.h"
#include "x11_manager.h"

#include "maul-window/event.h"

#include <stdio.h>
#include <time.h>

#define WIDTH   320.0f
#define HEIGHT  200.0f
#define PLACE_X 300.0f
#define PLACE_Y 220.0f
// Where another program puts it.
#define MOVED_X 500.0f
#define MOVED_Y 400.0f
// How long a window has to stay as it is to be, and longer than a window
// manager is given, or a size that fills the screen to count as the window's
// own.
#define STAYS_NS 200000000ull
#define LONG_NS  700000000ull

typedef enum Step
{
    stepMade,
    stepPlaced,
    stepHidden,
    stepShown,
    stepBlinked,
    stepFullscreen,
    stepHiddenLeaving,
    stepShownAfterLeaving,
    stepHiddenFilled,
    stepShownAfterFilled,
    stepHiddenAgain,
    stepMovedByOther,
    stepShownMoved,
    stepPlacedBack,
    stepMaximized,
    stepMaximizedFull,
    stepWindowedAgain,
    // With the test's own window manager only: another is not late when told,
    // and may have its own way with a window as large as the screen.
    stepHiddenLate,
    stepMovedAfterLate,
    stepShownMovedAfterLate,
    stepPlacedAfterLate,
    stepHiddenFilledLate,
    stepShownAfterFilledLate,
    stepSizedByOther,
    stepHiddenLarge,
    stepShownLarge,
    stepCount,
} Step;

static const char* const s_steps[] = {"made",
                                      "placed",
                                      "hidden",
                                      "shown where it was hidden",
                                      "hidden and shown in one frame",
                                      "fullscreen",
                                      "hidden as it leaves fullscreen",
                                      "shown where it was before fullscreen",
                                      "hidden as the user makes it fullscreen",
                                      "shown where it was before the user did",
                                      "hidden once more",
                                      "moved by another program while it is hidden",
                                      "shown where the other program put it",
                                      "placed back",
                                      "maximized",
                                      "fullscreen from maximized",
                                      "windowed again after both",
                                      "hidden, and let go of late",
                                      "moved by another program once it was let go of",
                                      "shown where that program put it",
                                      "placed back once more",
                                      "hidden as the user makes it fullscreen, and let go of late",
                                      "shown where it was before that and the user",
                                      "made as large as the screen by another program",
                                      "hidden as large as the screen",
                                      "shown as large as it was"};

typedef struct Program
{
    Manager manager;
    bool decorated;
    Step step;
    uint64_t stepNs;
    // Since when the window is as it is to be, or 0.
    uint64_t rightNs;
    mwinWindowId window;
} Program;

static mwinResult Create(mwinContext* context, Program* program)
{
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){WIDTH, HEIGHT};
    def.style = mwin_styleResizable | (program->decorated ? mwin_styleDecorated : 0);
    // Each of the two ways to let go of a window once.
    program->manager.movesLast = program->decorated;
    program->step = stepMade;
    program->stepNs = NowNs();
    program->rightNs = 0;
    return mwinCreateWindow(context, &def, &program->window, nullptr);
}

static bool IsHiddenStep(Step step)
{
    return step == stepHidden || step == stepHiddenLeaving || step == stepHiddenFilled ||
           step == stepHiddenLate || step == stepHiddenFilledLate || step == stepHiddenAgain ||
           step == stepHiddenLarge;
}

// Whether the window is where its content was asked to be, in its size, by
// its state and by the X server.
static bool IsAt(const Program* program, const mwinWindowState* state, xcb_window_t window,
                 mwinPosition place, mwinSize size)
{
    xcb_connection_t* connection = program->manager.connection;
    xcb_translate_coordinates_reply_t* at = xcb_translate_coordinates_reply(
        connection, xcb_translate_coordinates(connection, window, program->manager.root, 0, 0),
        nullptr);
    bool right = at != nullptr && (float)at->dst_x == place.x && (float)at->dst_y == place.y;
    free(at);
    return right && state->position.x == place.x && state->position.y == place.y &&
           state->size.width == size.width && state->size.height == size.height;
}

static bool IsRight(mwinContext* context, Program* program, const mwinWindowState* state)
{
    xcb_window_t window = Handle(context, program->window);
    if (IsHiddenStep(program->step))
    {
        return !state->visible && StateOf(&program->manager, window) == stateWithdrawn;
    }
    if (program->step == stepMaximized)
    {
        return state->mode == mwin_modeMaximized &&
               Given(&program->manager, window, mwin_modeMaximized);
    }
    if (program->step == stepFullscreen || program->step == stepMaximizedFull)
    {
        return state->mode == mwin_modeBorderlessFullscreen &&
               Given(&program->manager, window, mwin_modeBorderlessFullscreen) &&
               state->size.width == (float)SCREEN_WIDTH;
    }
    if (program->step == stepMovedByOther || program->step == stepMovedAfterLate)
    {
        return !state->visible && IsAt(program, state, window, (mwinPosition){MOVED_X, MOVED_Y},
                                       (mwinSize){WIDTH, HEIGHT});
    }
    bool shows = state->visible && state->mode == mwin_modeWindowed &&
                 Given(&program->manager, window, mwin_modeWindowed);
    if (program->step == stepMade)
    {
        return shows;
    }
    bool moved = program->step == stepShownMoved || program->step == stepShownMovedAfterLate;
    bool large = program->step >= stepSizedByOther;
    mwinPosition place = large   ? (mwinPosition){0.0f, 0.0f}
                         : moved ? (mwinPosition){MOVED_X, MOVED_Y}
                                 : (mwinPosition){PLACE_X, PLACE_Y};
    mwinSize size =
        large ? (mwinSize){(float)SCREEN_WIDTH, (float)SCREEN_HEIGHT} : (mwinSize){WIDTH, HEIGHT};
    return shows && IsAt(program, state, window, place, size);
}

// The user has the window manager make the window fullscreen, as a pager
// does, and the X server has heard it before anything that follows.
static void FillByUser(const Manager* manager, xcb_window_t window)
{
    xcb_client_message_event_t message = {
        .response_type = XCB_CLIENT_MESSAGE,
        .format = 32,
        .window = window,
        .type = manager->atoms[atomNetState],
        .data.data32 = {1, manager->atoms[atomFullscreen], 0, 2, 0},
    };
    xcb_send_event(manager->connection, 0, manager->root,
                   XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY,
                   (const char*)&message);
    free(xcb_get_input_focus_reply(manager->connection, xcb_get_input_focus(manager->connection),
                                   nullptr));
}

// Takes a step to the next one.
static bool Ask(mwinContext* context, Program* program, Step next)
{
    static const uint32_t whole[4] = {0, 0, SCREEN_WIDTH, SCREEN_HEIGHT};
    static const uint32_t moved[2] = {(uint32_t)MOVED_X, (uint32_t)MOVED_Y};
    mwinWindowId window = program->window;
    switch (next)
    {
    case stepMovedByOther:
    case stepMovedAfterLate:
        xcb_configure_window(program->manager.connection, Handle(context, window),
                             XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, moved);
        xcb_flush(program->manager.connection);
        return true;
    case stepPlaced:
    case stepPlacedBack:
    case stepPlacedAfterLate:
        return mwinWindow_RequestPosition(context, window, (mwinPosition){PLACE_X, PLACE_Y},
                                          nullptr) == mwin_success;
    case stepMaximized:
        return mwinWindow_RequestMode(context, window, mwin_modeMaximized, nullptr) == mwin_success;
    case stepWindowedAgain:
        return mwinWindow_RequestMode(context, window, mwin_modeWindowed, nullptr) == mwin_success;
    case stepFullscreen:
    case stepMaximizedFull:
        return mwinWindow_RequestMode(context, window, mwin_modeBorderlessFullscreen, nullptr) ==
               mwin_success;
    case stepBlinked:
        return mwinWindow_RequestVisible(context, window, false, nullptr) == mwin_success &&
               mwinWindow_RequestVisible(context, window, true, nullptr) == mwin_success;
    case stepHiddenLeaving:
        return mwinWindow_RequestMode(context, window, mwin_modeWindowed, nullptr) ==
                   mwin_success &&
               mwinWindow_RequestVisible(context, window, false, nullptr) == mwin_success;
    case stepHiddenFilled:
    case stepHiddenFilledLate:
        FillByUser(&program->manager, Handle(context, window));
        return mwinWindow_RequestVisible(context, window, false, nullptr) == mwin_success;
    case stepSizedByOther:
        xcb_configure_window(program->manager.connection, Handle(context, window),
                             XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH |
                                 XCB_CONFIG_WINDOW_HEIGHT,
                             whole);
        xcb_flush(program->manager.connection);
        return true;
    default:
        return mwinWindow_RequestVisible(context, window, !IsHiddenStep(next), nullptr) ==
               mwin_success;
    }
}

static mwinResult Init(mwinContext* context, void* user)
{
    return Create(context, user);
}

// Goes on once a step is done or late. True when the last one is.
static bool Advance(mwinContext* context, Program* program)
{
    Step last = program->manager.runs ? stepWindowedAgain : stepShownLarge;
    if (program->step == last)
    {
        CHECK(mwinDestroyWindow(context, program->window) == mwin_success, "closed");
        program->decorated = !program->decorated;
        return !program->decorated || Create(context, program) != mwin_success;
    }
    program->step += 1;
    program->stepNs = NowNs();
    program->rightNs = 0;
    CHECK(Ask(context, program, program->step), s_steps[program->step]);
    return false;
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
    }
    bool idle = (program->step == stepHiddenLate || program->step == stepHiddenFilledLate) &&
                NowNs() - program->stepNs < LONG_NS;
    if (!program->manager.runs && !idle)
    {
        (void)Manage(&program->manager);
    }
    struct timespec pause = {0, 1000000};
    // hygiene: yields between frames; the wait ends on a report, within the deadline
    (void)nanosleep(&pause, nullptr);
    mwinWindowState state = {0};
    (void)!mwinWindow_GetState(context, program->window, &state);
    uint64_t now = NowNs();
    bool right = state.created && IsRight(context, program, &state);
    program->rightNs = !right ? 0 : program->rightNs == 0 ? now : program->rightNs;
    // Hidden for long, it is still to come back as it was.
    bool lasts = program->step == stepSizedByOther || program->step == stepHiddenFilled;
    uint64_t stays = lasts ? LONG_NS : STAYS_NS;
    bool done = right && now - program->rightNs >= stays;
    bool late = now - program->stepNs > STEP_NS;
    if (!done && !late)
    {
        return mwin_frameContinue;
    }
    (void)printf("%s, %s, %s: mode %d, visible %d, at %.0f %.0f, %.0f by %.0f\n",
                 done ? "ok" : "LATE", program->decorated ? "decorated" : "undecorated",
                 s_steps[program->step], (int)state.mode, state.visible, (double)state.position.x,
                 (double)state.position.y, (double)state.size.width, (double)state.size.height);
    CHECK(done, s_steps[program->step]);
    return Advance(context, program) ? mwin_frameStop : mwin_frameContinue;
}

int main(int argc, char** argv)
{
    static Program program;
    ManagerStart(&program.manager, argc, argv);
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success, "the program runs");
    ManagerStop(&program.manager);
    return s_failures == 0 ? 0 : 1;
}
