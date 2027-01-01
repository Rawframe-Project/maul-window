// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A decorated X11 window hidden and shown again, many times, each time a
// little longer after the hide, from the same frame to some milliseconds: it
// is where it was each time, and in its size, or in the mode it was made in.
// A window manager lets go of a window in steps, and the show falls between
// any two of them.
// In each of the four modes, one after another, or in the one asked for.
// Arguments: blinks=N how often in each mode, "all" for more than is the
// rule; mode=N only the one; frames=N always so many frames after the hide;
// "least" for a window that gets no smaller than it is, "ratio" for one that
// keeps its width to height; "running" for the window manager that runs, in
// place of x11_manager.h's, which goes through both of its ways to let go.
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
// The frames between a hide and the show after it: none, one, up to this.
#define MOST_FRAMES 20
// A frame's length, and how long a window has to stay as it is to be.
#define FRAME_NS 400000
#define STAYS_NS 30000000ull

typedef struct Program
{
    Manager manager;
    mwinWindowId window;
    int blinks;
    mwinWindowMode mode;
    // The mode asked for, or -1 for each.
    int only;
    // The frames between a hide and the show, or -1 for each number of them.
    int after;
    bool least;
    bool ratio;
    int all;
    // What the program heard since the last hide.
    char heard[256];
    int done;
    int wrong;
    // The frames until it is shown again, or -1 once it was.
    int frames;
    uint64_t stepNs;
    // Since when it is as it is to be, or 0.
    uint64_t rightNs;
} Program;

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){WIDTH, HEIGHT};
    def.style = mwin_styleResizable | mwin_styleDecorated;
    program->frames = -1;
    program->stepNs = NowNs();
    def.mode = program->mode;
    mwinResult made = mwinCreateWindow(context, &def, &program->window, nullptr);
    if (made == mwin_success && program->least)
    {
        made = mwinWindow_RequestSizeLimits(context, program->window, def.size, (mwinSize){0},
                                            nullptr);
    }
    if (made == mwin_success && program->ratio)
    {
        made = mwinWindow_RequestAspectRatio(context, program->window, (uint32_t)WIDTH,
                                             (uint32_t)HEIGHT, nullptr);
    }
    if (made != mwin_success || program->mode != mwin_modeWindowed)
    {
        return made;
    }
    return mwinWindow_RequestPosition(context, program->window, (mwinPosition){PLACE_X, PLACE_Y},
                                      nullptr);
}

// Whether the window shows as it was, by its state and by the X server or the
// window manager.
static bool IsRight(mwinContext* context, const Program* program, mwinWindowState* state)
{
    if (mwinWindow_GetState(context, program->window, state) != mwin_success || !state->created)
    {
        return false;
    }
    if (program->mode != mwin_modeWindowed)
    {
        return state->mode == program->mode &&
               state->visible == (program->mode != mwin_modeMinimized) &&
               Given(&program->manager, Handle(context, program->window), program->mode);
    }
    xcb_connection_t* connection = program->manager.connection;
    xcb_translate_coordinates_reply_t* at = xcb_translate_coordinates_reply(
        connection,
        xcb_translate_coordinates(connection, Handle(context, program->window),
                                  program->manager.root, 0, 0),
        nullptr);
    bool there = at != nullptr && (float)at->dst_x == PLACE_X && (float)at->dst_y == PLACE_Y;
    free(at);
    return there && state->visible && state->position.x == PLACE_X &&
           state->position.y == PLACE_Y && state->size.width == WIDTH &&
           state->size.height == HEIGHT;
}

static void Hide(mwinContext* context, Program* program)
{
    program->heard[0] = '\0';
    CHECK(mwinWindow_RequestVisible(context, program->window, false, nullptr) == mwin_success,
          "hide");
    program->frames = program->after >= 0 ? program->after : program->done % MOST_FRAMES;
    program->manager.movesLast = program->done / MOST_FRAMES % 2 != 0;
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        size_t length = strlen(program->heard);
        (void)snprintf(program->heard + length, sizeof(program->heard) - length, " %d%s%.0d",
                       (int)event.kind, event.kind == mwin_eventModeChanged ? "=" : "",
                       event.kind == mwin_eventModeChanged ? (int)event.data.mode : 0);
    }
    if (!program->manager.runs)
    {
        (void)Manage(&program->manager);
    }
    struct timespec pause = {0, FRAME_NS};
    // hygiene: a frame's length, not a wait for anything
    (void)nanosleep(&pause, nullptr);
    uint64_t now = NowNs();
    if (program->frames >= 0)
    {
        if (program->frames == 0)
        {
            CHECK(mwinWindow_RequestVisible(context, program->window, true, nullptr) ==
                      mwin_success,
                  "show");
            program->stepNs = now;
            program->rightNs = 0;
        }
        program->frames -= 1;
        return mwin_frameContinue;
    }
    mwinWindowState state = {0};
    bool right = IsRight(context, program, &state);
    program->rightNs = !right ? 0 : program->rightNs == 0 ? now : program->rightNs;
    bool stays = right && now - program->rightNs >= STAYS_NS;
    // It is there in a moment, or does not come there.
    bool late = now - program->stepNs > 1000000000ull;
    if (!stays && !late)
    {
        return mwin_frameContinue;
    }
    if (!stays)
    {
        const Manager* manager = &program->manager;
        xcb_window_t window = Handle(context, program->window);
        (void)printf("WRONG: made in mode %d, shown %d frames after it was hidden: mode %d, "
                     "visible %d, at %.0f "
                     "%.0f, %.0f by %.0f; by the window manager state %u, mapped %d, maximized %d; "
                     "heard%s\n",
                     (int)program->mode,
                     program->after >= 0 ? program->after : (program->done - 1) % MOST_FRAMES,
                     (int)state.mode, state.visible, (double)state.position.x,
                     (double)state.position.y, (double)state.size.width, (double)state.size.height,
                     (unsigned)StateOf(manager, window), Mapped(manager, window),
                     Has(manager, window, atomVertical), program->heard);
        program->wrong += 1;
        CHECK(program->mode != mwin_modeWindowed
                  ? mwinWindow_RequestMode(context, program->window, program->mode, nullptr) ==
                        mwin_success
                  : mwinWindow_RequestPosition(context, program->window,
                                               (mwinPosition){PLACE_X, PLACE_Y},
                                               nullptr) == mwin_success,
              "placed back");
    }
    if (program->done == program->blinks)
    {
        program->all += program->done;
        program->done = 0;
        CHECK(mwinDestroyWindow(context, program->window) == mwin_success, "closed");
        if (program->only >= 0 || program->mode == mwin_modeMaximized)
        {
            return mwin_frameStop;
        }
        program->mode += 1;
        return Init(context, program) == mwin_success ? mwin_frameContinue : mwin_frameStop;
    }
    Hide(context, program);
    program->done += 1;
    return mwin_frameContinue;
}

int main(int argc, char** argv)
{
    static Program program;
    program.blinks = 2 * MOST_FRAMES;
    program.only = -1;
    program.after = -1;
    for (int i = 1; i < argc; i++)
    {
        if (strncmp(argv[i], "blinks=", 7) == 0)
        {
            program.blinks = (int)strtol(argv[i] + 7, nullptr, 10);
        }
        if (strcmp(argv[i], "all") == 0)
        {
            program.blinks = 10 * MOST_FRAMES;
        }
        if (strncmp(argv[i], "frames=", 7) == 0)
        {
            program.after = (int)strtol(argv[i] + 7, nullptr, 10);
        }
        program.least = program.least || strcmp(argv[i], "least") == 0;
        program.ratio = program.ratio || strcmp(argv[i], "ratio") == 0;
        if (strncmp(argv[i], "mode=", 5) == 0)
        {
            program.only = (int)strtol(argv[i] + 5, nullptr, 10);
            program.mode = (mwinWindowMode)program.only;
        }
    }
    ManagerStart(&program.manager, argc, argv);
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success, "the program runs");
    (void)printf("%d times, %d wrong\n", program.all, program.wrong);
    CHECK(program.wrong == 0 && program.all == program.blinks * (program.only >= 0 ? 1 : 4),
          "as it was, every time");
    ManagerStop(&program.manager);
    return s_failures == 0 ? 0 : 1;
}
