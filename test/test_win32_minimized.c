// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A window the user minimizes from each mode, read back from Windows and
// from the program's own state: the program is told once, the window has its
// mode again as the user brings it back, and minimized once more it takes
// each mode it is asked for, also one asked for while it is hidden. Asked
// for minimized, it is left as it is, and has its mode again after that.

#include "test_harness.h"

#include "maul-window/event.h"
#include "maul-window/native.h"
#include "maul-window/window.h"

#include <stdio.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// How long one step may take.
#define DEADLINE_MS 5000u
#define MODE_COUNT  4
#define NO_REQUEST  (-1)

static const char* const s_names[MODE_COUNT] = {"windowed", "fullscreen", "minimized", "maximized"};
static const mwinWindowMode s_from[] = {mwin_modeWindowed, mwin_modeBorderlessFullscreen,
                                        mwin_modeMaximized};
#define FROM_COUNT (sizeof(s_from) / sizeof(s_from[0]))
// Each mode asked for, of a window that shows and of a hidden one.
#define CASE_COUNT (FROM_COUNT * MODE_COUNT * 2)

typedef enum Phase
{
    phaseMade,
    phaseMinimized,
    phaseBack,
    phaseMinimizedAgain,
    phaseHidden,
    phaseAskedHidden,
    phaseAsked,
    phaseLastBack,
} Phase;

typedef struct Program
{
    size_t at;
    Phase phase;
    ULONGLONG phaseMs;
    mwinWindowId window;
    mwinRequestId request;
    // The last request's outcome, or NO_REQUEST before it is answered.
    int outcome;
    // How often the program was told that the window is minimized.
    int told;
} Program;

static mwinWindowMode From(const Program* program)
{
    return s_from[program->at / ((size_t)MODE_COUNT * 2)];
}

static mwinWindowMode Asked(const Program* program)
{
    return (mwinWindowMode)(program->at / 2 % MODE_COUNT);
}

static bool IsHiddenCase(const Program* program)
{
    return program->at % 2 == 1;
}

static mwinWindowMode ModeOf(HWND hwnd)
{
    MONITORINFO monitor = {.cbSize = sizeof(monitor)};
    RECT rect;
    GetWindowRect(hwnd, &rect);
    GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor);
    return IsIconic(hwnd)                         ? mwin_modeMinimized
           : IsZoomed(hwnd)                       ? mwin_modeMaximized
           : EqualRect(&rect, &monitor.rcMonitor) ? mwin_modeBorderlessFullscreen
                                                  : mwin_modeWindowed;
}

static mwinResult Create(mwinContext* context, Program* program)
{
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){320.0f, 200.0f};
    def.mode = From(program);
    program->phase = phaseMade;
    program->phaseMs = GetTickCount64();
    program->outcome = NO_REQUEST;
    program->told = 0;
    return mwinCreateWindow(context, &def, &program->window, &program->request);
}

static void Ask(mwinResult asked, Program* program)
{
    CHECK(asked == mwin_success, "asked for");
    program->outcome = NO_REQUEST;
}

// What the window is to be by the end of a phase.
static mwinWindowMode Wanted(const Program* program)
{
    switch (program->phase)
    {
    case phaseMade:
    case phaseBack:
    case phaseLastBack:
        return From(program);
    case phaseAskedHidden:
    case phaseAsked:
        return Asked(program);
    default:
        return mwin_modeMinimized;
    }
}

static void Next(mwinContext* context, Program* program, HWND hwnd)
{
    mwinWindowId id = program->window;
    mwinRequestId* request = &program->request;
    switch (program->phase)
    {
    case phaseMade:
    case phaseBack:
        // As by its button.
        PostMessageW(hwnd, WM_SYSCOMMAND, SC_MINIMIZE, 0);
        break;
    case phaseMinimized:
        CHECK(program->told == 1, "the program is told once that it is minimized");
        PostMessageW(hwnd, WM_SYSCOMMAND, SC_RESTORE, 0);
        break;
    case phaseMinimizedAgain:
        if (IsHiddenCase(program))
        {
            Ask(mwinWindow_RequestVisible(context, id, false, request), program);
            break;
        }
        Ask(mwinWindow_RequestMode(context, id, Asked(program), request), program);
        program->phase = phaseAskedHidden;
        break;
    case phaseHidden:
        Ask(mwinWindow_RequestMode(context, id, Asked(program), request), program);
        break;
    case phaseAskedHidden:
        Ask(mwinWindow_RequestVisible(context, id, true, request), program);
        break;
    case phaseAsked:
        if (Asked(program) == mwin_modeMinimized && !IsHiddenCase(program))
        {
            PostMessageW(hwnd, WM_SYSCOMMAND, SC_RESTORE, 0);
            break;
        }
        program->phase = phaseLastBack;
        break;
    default:
        break;
    }
    program->phase += 1;
    program->phaseMs = GetTickCount64();
}

static void Advance(mwinContext* context, Program* program)
{
    mwinNativeHandles handles;
    mwinWindowState state;
    if (program->outcome == NO_REQUEST ||
        mwinWindow_GetNativeHandles(context, program->window, &handles) != mwin_success ||
        mwinWindow_GetState(context, program->window, &state) != mwin_success)
    {
        return;
    }
    HWND hwnd = (HWND)handles.handles.win32.hwnd;
    bool shown = program->phase != phaseHidden && program->phase != phaseAskedHidden;
    mwinWindowMode wanted = Wanted(program);
    bool right = state.mode == wanted && state.visible == shown &&
                 (!shown || (IsWindowVisible(hwnd) && ModeOf(hwnd) == wanted));
    if (!right && GetTickCount64() - program->phaseMs < DEADLINE_MS)
    {
        return;
    }
    if (!right || program->outcome != (int)mwin_outcomeDone)
    {
        (void)printf("WRONG: from %s, asked %s%s, phase %d: outcome %d, %s by its state, %s by "
                     "Windows\n",
                     s_names[From(program)], s_names[Asked(program)],
                     IsHiddenCase(program) ? " hidden" : "", (int)program->phase, program->outcome,
                     s_names[state.mode], s_names[ModeOf(hwnd)]);
    }
    CHECK(right && program->outcome == (int)mwin_outcomeDone, "the window has its mode");
    Next(context, program, hwnd);
    if (program->phase <= phaseLastBack)
    {
        return;
    }
    CHECK(mwinDestroyWindow(context, program->window) == mwin_success, "destroy");
    program->at += 1;
    if (program->at < CASE_COUNT)
    {
        CHECK(Create(context, program) == mwin_success, "the next window");
    }
}

static mwinResult Init(mwinContext* context, void* user)
{
    return Create(context, user);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        const mwinCompletion* completion = &event.data.completion;
        if (event.kind == mwin_eventRequestCompleted &&
            completion->request.index1 == program->request.index1 &&
            completion->request.generation == program->request.generation)
        {
            program->outcome = (int)completion->outcome;
        }
        program->told +=
            event.kind == mwin_eventModeChanged && event.data.mode == mwin_modeMinimized;
    }
    Advance(context, program);
    return program->at == CASE_COUNT ? mwin_frameStop : mwin_frameContinue;
}

int main(void)
{
    static Program program;
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success, "the program runs");
    CHECK(program.at == CASE_COUNT, "every window tried");
    return s_failures == 0 ? 0 : 1;
}
