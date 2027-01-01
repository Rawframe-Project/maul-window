// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// What becomes of an X11 window without the program's asking, by
// x11_manager.h's window manager:
// - one that showed maximized and is windowed a moment later, in its own width
//   and lower by its frame, as Mutter leaves it, is maximized again;
// - one given any other size with that, as by a user or an extension that
//   tiles, stays windowed in it. Its size comes a turn after its mode;
// - a minimized one that is asked to be windowed and hidden in one frame
//   never says that it shows, where the window manager keeps it mapped;
// - one made maximized and minimized in one frame, which the window manager
//   took maximized away from, is maximized as the user brings it back, however
//   long after;
// - where it was not taken away, and the user does that while the window is
//   minimized, it is windowed as the program gives it the keyboard;
// - one that the user has in full screen just as the program asks for
//   maximized, after its decoration changed, is maximized in the end: the
//   window manager reads that only once the program heard of full screen.
// Skipped (exit status 77) without Xvfb.

#include "test_harness.h"
#include "x11_manager.h"

#include "maul-window/event.h"

#include <stdio.h>
#include <time.h>

#define WIDTH  320
#define HEIGHT 200
// A frame's title bar.
#define TITLE 37
// How long nothing is to happen: more than the library may still act in.
#define STAYS_NS 700000000ull
// How long the program and the user take to cross: less than the library
// still acts in.
#define CROSSES_NS 50000000ull

typedef struct Case
{
    const char* what;
    // The size the window is given as it loses the mode.
    uint32_t size[2];
    mwinWindowMode ends;
} Case;

static const Case s_cases[] = {
    {"lower by the frame", {WIDTH, HEIGHT - TITLE}, mwin_modeMaximized},
    {"lower by more", {WIDTH, HEIGHT - TITLE - 1}, mwin_modeWindowed},
    {"tiled", {SCREEN_WIDTH / 2, SCREEN_HEIGHT - TITLE}, mwin_modeWindowed},
    {"its own size", {WIDTH, HEIGHT}, mwin_modeWindowed},
};
#define CASE_COUNT ((int)(sizeof(s_cases) / sizeof(s_cases[0])))
// The cases after those: the window that is hidden, the one that the user
// brings back, the one that the user has windowed, and the one that the user
// has in full screen.
#define CASE_HIDDEN CASE_COUNT
#define CASE_BACK   (CASE_COUNT + 1)
#define CASE_USER   (CASE_COUNT + 2)
#define CASE_CROSS  (CASE_COUNT + 3)

typedef enum Step
{
    stepShows,
    stepLost,
    stepSized,
    // Of the window that is hidden.
    stepMinimizes,
    stepHides,
    // Of the one that the user brings back.
    stepBack,
    // Of the one that the user has windowed, and as it was given the keyboard.
    stepUser,
    stepFocused,
    // Of the one in full screen: without its decoration, in full screen with
    // the window manager reading nothing, and as that reads on.
    stepStyled,
    stepCrossed,
    stepRead,
} Step;

typedef struct Program
{
    Manager manager;
    xcb_atom_t extents;
    mwinWindowId window;
    int at;
    Step step;
    uint64_t stepNs;
    // How often it said that it shows or is hidden, since the step began.
    int told;
    // The window manager reads nothing of what it is asked.
    bool holds;
} Program;

static void Begin(Program* program, Step step)
{
    program->step = step;
    program->stepNs = NowNs();
    program->told = 0;
}

static mwinResult Create(mwinContext* context, Program* program)
{
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){(float)WIDTH, (float)HEIGHT};
    def.mode = program->at == CASE_HIDDEN ? mwin_modeWindowed : mwin_modeMaximized;
    program->manager.likeMutter = program->at == CASE_HIDDEN || program->at == CASE_BACK;
    Begin(program, stepShows);
    mwinResult made = mwinCreateWindow(context, &def, &program->window, nullptr);
    return made != mwin_success || (program->at != CASE_BACK && program->at != CASE_USER)
               ? made
               : mwinWindow_RequestMode(context, program->window, mwin_modeMinimized, nullptr);
}

static mwinResult Init(mwinContext* context, void* user)
{
    return Create(context, user);
}

// The window manager takes the mode away.
static void Lose(const Program* program, xcb_window_t window)
{
    const Manager* manager = &program->manager;
    const uint32_t extents[4] = {0, 0, TITLE, 0};
    xcb_change_property(manager->connection, XCB_PROP_MODE_REPLACE, window, program->extents,
                        XCB_ATOM_CARDINAL, 32, 4, extents);
    Change(manager, window, manager->atoms[atomVertical], false);
    Change(manager, window, manager->atoms[atomHorizontal], false);
    xcb_flush(manager->connection);
}

// The user brings the window back, which is as Mutter left it.
static void BringBackLower(Program* program, xcb_window_t window)
{
    Manager* manager = &program->manager;
    const uint32_t size[2] = {WIDTH, HEIGHT - TITLE};
    Lose(program, window);
    xcb_configure_window(manager->connection, window,
                         XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, size);
    BringBack(manager, window);
    xcb_flush(manager->connection);
}

// The user has the window, which is maximized, in full screen.
static void FillByUser(Program* program, xcb_window_t window)
{
    Manager* manager = &program->manager;
    Change(manager, window, manager->atoms[atomFullscreen], true);
    Change(manager, window, manager->atoms[atomVertical], false);
    Change(manager, window, manager->atoms[atomHorizontal], false);
    Fill(manager, window, true);
    xcb_flush(manager->connection);
}

// Whether the step is over, and the next one begun; the last ends the case.
static bool Advance(mwinContext* context, Program* program, const mwinWindowState* state)
{
    Manager* manager = &program->manager;
    xcb_window_t window = Handle(context, program->window);
    uint64_t sinceNs = NowNs() - program->stepNs;
    switch (program->step)
    {
    case stepShows:
        if (program->at == CASE_BACK || program->at == CASE_USER)
        {
            if (state->mode == mwin_modeMinimized && !state->visible && sinceNs > STAYS_NS)
            {
                bool lost = program->at == CASE_BACK;
                CHECK(Has(manager, window, atomVertical) != lost, "maximized beneath or not");
                if (lost)
                {
                    BringBackLower(program, window);
                }
                else
                {
                    Lose(program, window);
                }
                Begin(program, lost ? stepBack : stepUser);
            }
        }
        else if (program->at == CASE_HIDDEN && state->visible)
        {
            CHECK(mwinWindow_RequestMode(context, program->window, mwin_modeMinimized, nullptr) ==
                      mwin_success,
                  "minimized");
            Begin(program, stepMinimizes);
        }
        else if (state->visible && state->mode == mwin_modeMaximized)
        {
            Lose(program, window);
            Begin(program, stepLost);
        }
        return false;
    case stepLost:
        if (state->mode == mwin_modeWindowed)
        {
            xcb_configure_window(manager->connection, window,
                                 XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT,
                                 s_cases[program->at].size);
            xcb_flush(manager->connection);
            Begin(program, stepSized);
        }
        return false;
    case stepSized:
        if (sinceNs < STAYS_NS)
        {
            return false;
        }
        CHECK(state->mode == s_cases[program->at].ends &&
                  Given(manager, window, s_cases[program->at].ends) &&
                  state->size.width == (float)s_cases[program->at].size[0] &&
                  state->size.height == (float)s_cases[program->at].size[1],
              s_cases[program->at].what);
        return true;
    case stepMinimizes:
        if (state->mode == mwin_modeMinimized && !state->visible)
        {
            CHECK(Mapped(manager, window), "kept mapped");
            CHECK(mwinWindow_RequestMode(context, program->window, mwin_modeWindowed, nullptr) ==
                          mwin_success &&
                      mwinWindow_RequestVisible(context, program->window, false, nullptr) ==
                          mwin_success,
                  "windowed and hidden in one frame");
            Begin(program, stepHides);
        }
        return false;
    case stepBack:
        if (sinceNs < STAYS_NS)
        {
            return false;
        }
        CHECK(state->mode == mwin_modeMaximized && state->visible &&
                  Given(manager, window, mwin_modeMaximized),
              "maximized as the user brings it back");
        return true;
    case stepUser:
        if (sinceNs < STAYS_NS)
        {
            return false;
        }
        CHECK(state->mode == mwin_modeMinimized &&
                  mwinWindow_RequestFocus(context, program->window, nullptr) == mwin_success,
              "the keyboard asked for");
        Begin(program, stepFocused);
        return false;
    case stepFocused:
        if (sinceNs < STAYS_NS)
        {
            return false;
        }
        CHECK(state->mode == mwin_modeWindowed && state->visible &&
                  Given(manager, window, mwin_modeWindowed),
              "windowed as the user had it");
        return true;
    default:
        if (sinceNs < STAYS_NS)
        {
            return false;
        }
        CHECK(program->told == 0 && !state->visible && !Mapped(manager, window), "never shows");
        return true;
    }
}

// The same of the window that the user has in full screen.
static bool AdvanceCrossed(mwinContext* context, Program* program, const mwinWindowState* state)
{
    Manager* manager = &program->manager;
    xcb_window_t window = Handle(context, program->window);
    uint64_t sinceNs = NowNs() - program->stepNs;
    switch (program->step)
    {
    case stepShows:
        if (state->visible && state->mode == mwin_modeMaximized)
        {
            CHECK(mwinWindow_RequestStyle(context, program->window, mwin_styleResizable, nullptr) ==
                      mwin_success,
                  "no decoration");
            Begin(program, stepStyled);
        }
        return false;
    case stepStyled:
        if (state->style == mwin_styleResizable && sinceNs > CROSSES_NS)
        {
            FillByUser(program, window);
            CHECK(mwinWindow_RequestMode(context, program->window, mwin_modeMaximized, nullptr) ==
                      mwin_success,
                  "maximized");
            program->holds = true;
            Begin(program, stepCrossed);
        }
        return false;
    case stepCrossed:
        if (state->mode == mwin_modeBorderlessFullscreen && sinceNs > CROSSES_NS)
        {
            program->holds = false;
            Begin(program, stepRead);
        }
        return false;
    default:
        if (sinceNs < STAYS_NS)
        {
            return false;
        }
        CHECK(state->mode == mwin_modeMaximized && Given(manager, window, mwin_modeMaximized),
              "maximized as the program asked last");
        return true;
    }
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        program->told += event.kind == mwin_eventShown || event.kind == mwin_eventHidden;
    }
    if (!program->holds)
    {
        (void)Manage(&program->manager);
    }
    mwinWindowState state = {0};
    (void)!mwinWindow_GetState(context, program->window, &state);
    if (NowNs() - program->stepNs > STEP_NS)
    {
        (void)printf("LATE: case %d, step %d, mode %d, visible %d, %.0f by %.0f\n", program->at,
                     (int)program->step, (int)state.mode, state.visible, (double)state.size.width,
                     (double)state.size.height);
        return mwin_frameStop;
    }
    bool over = program->at == CASE_CROSS ? AdvanceCrossed(context, program, &state)
                                          : Advance(context, program, &state);
    if (over)
    {
        CHECK(mwinDestroyWindow(context, program->window) == mwin_success, "closed");
        program->at += 1;
        if (program->at > CASE_CROSS)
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
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success && program.at == CASE_CROSS + 1, "every case");
    ManagerStop(&program.manager);
    return s_failures == 0 ? 0 : 1;
}
