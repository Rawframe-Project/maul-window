// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// An X11 window taken from every mode, decorated and not, to every mode,
// decorated and not: eight by eight, each once, in one walk of one window.
// After each step it has the mode by its state and by the window manager,
// shows unless it is minimized, and is as large as the mode has it: windowed
// in its own size and near the place it had first, fullscreen the screen,
// maximized most of it.
// The window manager is x11_manager.h's, or the one that runs with the
// argument "running".
// Skipped (exit status 77) without Xvfb.

#include "test_harness.h"
#include "x11_manager.h"

#include "maul-window/event.h"

#include <math.h>
#include <stdio.h>
#include <time.h>

#define WIDTH  320.0f
#define HEIGHT 200.0f
// How far a frame may move the window's content, across and down.
#define ACROSS 20.0f
#define DOWN   60.0f
// A mode and whether it is decorated, as one number.
#define KINDS 8
#define STEPS (KINDS * KINDS)
// How long it has to stay as it is to be before the next step.
#define STAYS_NS 60000000ull

typedef struct Program
{
    Manager manager;
    mwinWindowId window;
    // The walk goes along every pair once.
    bool taken[KINDS][KINDS];
    int at;
    int before;
    int step;
    int wrong;
    // Where it first showed.
    mwinPosition first;
    bool placed;
    uint64_t stepNs;
    // Since when it is as it is to be, or 0.
    uint64_t rightNs;
} Program;

static mwinWindowMode ModeOf(int kind)
{
    return (mwinWindowMode)(kind / 2);
}

static mwinWindowStyle StyleOf(int kind)
{
    return mwin_styleResizable | (kind % 2 != 0 ? mwin_styleDecorated : 0);
}

// The next of the walk: the highest kind not gone to from here yet, which
// goes along every pair and ends where it began.
static int NextOf(const Program* program)
{
    for (int kind = KINDS - 1; kind >= 0; kind--)
    {
        if (!program->taken[program->at][kind])
        {
            return kind;
        }
    }
    return -1;
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){WIDTH, HEIGHT};
    def.style = StyleOf(0);
    program->stepNs = NowNs();
    return mwinCreateWindow(context, &def, &program->window, nullptr);
}

static bool IsRight(mwinContext* context, const Program* program, mwinWindowState* state)
{
    mwinWindowMode mode = ModeOf(program->at);
    if (mwinWindow_GetState(context, program->window, state) != mwin_success || !state->created ||
        state->mode != mode || state->style != StyleOf(program->at) ||
        state->visible != (mode != mwin_modeMinimized) ||
        !Given(&program->manager, Handle(context, program->window), mode))
    {
        return false;
    }
    switch (mode)
    {
    case mwin_modeWindowed:
        return state->size.width == WIDTH && state->size.height == HEIGHT &&
               (!program->placed || (fabsf(state->position.x - program->first.x) <= ACROSS &&
                                     fabsf(state->position.y - program->first.y) <= DOWN));
    case mwin_modeBorderlessFullscreen:
        return state->size.width == (float)SCREEN_WIDTH &&
               state->size.height == (float)SCREEN_HEIGHT;
    case mwin_modeMaximized:
        // The test's own window manager gives it the mode alone.
        return !program->manager.runs || (state->size.width > 0.9f * (float)SCREEN_WIDTH &&
                                          state->size.height > 0.8f * (float)SCREEN_HEIGHT);
    default:
        return true;
    }
}

static void Report(const Program* program, const mwinWindowState* state)
{
    static const char* const modes[] = {"windowed", "fullscreen", "minimized", "maximized"};
    (void)printf("WRONG: %s%s to %s%s: mode %d, visible %d, at %.0f %.0f, %.0f by %.0f\n",
                 modes[program->before / 2], program->before % 2 != 0 ? " decorated" : "",
                 modes[program->at / 2], program->at % 2 != 0 ? " decorated" : "", (int)state->mode,
                 state->visible, (double)state->position.x, (double)state->position.y,
                 (double)state->size.width, (double)state->size.height);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
    }
    if (!program->manager.runs)
    {
        (void)Manage(&program->manager);
    }
    struct timespec pause = {0, 1000000};
    // hygiene: yields between frames; the wait ends on a report, within the deadline
    (void)nanosleep(&pause, nullptr);
    uint64_t now = NowNs();
    mwinWindowState state = {0};
    bool right = IsRight(context, program, &state);
    program->rightNs = !right ? 0 : program->rightNs == 0 ? now : program->rightNs;
    bool stays = right && now - program->rightNs >= STAYS_NS;
    if (!stays && now - program->stepNs < STEP_NS / 2)
    {
        return mwin_frameContinue;
    }
    if (!stays)
    {
        Report(program, &state);
        program->wrong += 1;
    }
    if (!program->placed)
    {
        program->first = state.position;
        program->placed = true;
    }
    int next = NextOf(program);
    if (next < 0)
    {
        return mwin_frameStop;
    }
    program->taken[program->at][next] = true;
    program->before = program->at;
    program->at = next;
    program->step += 1;
    program->stepNs = now;
    program->rightNs = 0;
    CHECK(
        mwinWindow_RequestStyle(context, program->window, StyleOf(next), nullptr) == mwin_success &&
            mwinWindow_RequestMode(context, program->window, ModeOf(next), nullptr) == mwin_success,
        "asked for");
    return mwin_frameContinue;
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
    (void)printf("%d steps, %d wrong\n", program.step, program.wrong);
    CHECK(program.step == STEPS, "from every mode to every mode");
    CHECK(program.wrong == 0, "in each mode as it is to be");
    ManagerStop(&program.manager);
    return s_failures == 0 ? 0 : 1;
}
