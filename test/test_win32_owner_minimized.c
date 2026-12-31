// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A dialog whose owner is minimized and comes back, read back from Windows
// and from the program's own state: it goes with its owner and comes back
// with it, in the mode it had, or in the one asked for meanwhile; one the
// program hid, before or meanwhile, stays hidden, and one it showed again
// meanwhile stays shown.

#include "test_harness.h"

#include "maul-window/event.h"
#include "maul-window/native.h"
#include "maul-window/window.h"

#include <stdio.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define STEP_MS 1500u

// What is asked of the dialog besides the modes.
enum
{
    askNothing = -1,
    askHide = 10,
    askShow,
};

typedef struct Case
{
    mwinWindowMode mode;
    bool visible;
    // Asked for while the owner is minimized.
    int asked;
    // How it is once the owner is back.
    bool shown;
    mwinWindowMode last;
    const char* what;
} Case;

static const Case s_cases[] = {
    {mwin_modeWindowed, true, askNothing, true, mwin_modeWindowed, "windowed"},
    {mwin_modeMaximized, true, askNothing, true, mwin_modeMaximized, "maximized"},
    {mwin_modeMinimized, true, askNothing, true, mwin_modeMinimized, "minimized"},
    {mwin_modeBorderlessFullscreen, true, askNothing, true, mwin_modeBorderlessFullscreen,
     "fullscreen"},
    {mwin_modeWindowed, false, askNothing, false, mwin_modeWindowed, "hidden before"},
    {mwin_modeWindowed, true, mwin_modeMaximized, true, mwin_modeMaximized,
     "windowed, asked maximized"},
    {mwin_modeWindowed, true, mwin_modeMinimized, true, mwin_modeMinimized,
     "windowed, asked minimized"},
    {mwin_modeWindowed, true, mwin_modeBorderlessFullscreen, true, mwin_modeBorderlessFullscreen,
     "windowed, asked fullscreen"},
    {mwin_modeMaximized, true, mwin_modeWindowed, true, mwin_modeWindowed,
     "maximized, asked windowed"},
    {mwin_modeMinimized, true, mwin_modeWindowed, true, mwin_modeWindowed,
     "minimized, asked windowed"},
    {mwin_modeBorderlessFullscreen, true, mwin_modeWindowed, true, mwin_modeWindowed,
     "fullscreen, asked windowed"},
    {mwin_modeWindowed, true, askHide, false, mwin_modeWindowed, "asked hidden"},
    {mwin_modeMaximized, true, askHide, false, mwin_modeMaximized, "maximized, asked hidden"},
    {mwin_modeWindowed, true, askShow, true, mwin_modeWindowed, "asked shown"},
};
#define CASE_COUNT (sizeof(s_cases) / sizeof(s_cases[0]))

typedef enum Phase
{
    phaseMade,
    phaseGone,
    phaseAsked,
    phaseBack,
} Phase;

typedef struct Program
{
    ULONGLONG stepMs;
    size_t at;
    Phase phase;
    mwinWindowId owner;
    mwinWindowId dialog;
    int asked;
    int answered;
} Program;

static HWND Handle(mwinContext* context, mwinWindowId window)
{
    mwinNativeHandles handles;
    return mwinWindow_GetNativeHandles(context, window, &handles) == mwin_success
               ? (HWND)handles.handles.win32.hwnd
               : nullptr;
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
    mwinResult made = mwinCreateWindow(context, &def, &program->owner, nullptr);
    def.owner = program->owner;
    def.mode = s_cases[program->at].mode;
    def.visible = s_cases[program->at].visible;
    if (made == mwin_success)
    {
        made = mwinCreateWindow(context, &def, &program->dialog, nullptr);
    }
    program->asked = 2;
    program->answered = 0;
    program->phase = phaseMade;
    program->stepMs = GetTickCount64();
    return made;
}

// Whether the dialog is hidden or shown, and in the mode, by Windows and by
// its state.
static bool Is(mwinContext* context, const Program* program, bool shown, mwinWindowMode mode)
{
    mwinWindowState state;
    HWND hwnd = Handle(context, program->dialog);
    return mwinWindow_GetState(context, program->dialog, &state) == mwin_success &&
           (IsWindowVisible(hwnd) != 0) == shown && state.visible == shown && state.mode == mode &&
           (!shown || ModeOf(hwnd) == mode);
}

static bool Holds(mwinContext* context, const Program* program)
{
    const Case* dialog = &s_cases[program->at];
    bool minimized = IsIconic(Handle(context, program->owner)) != 0;
    switch (program->phase)
    {
    case phaseMade:
        return !minimized && Is(context, program, dialog->visible, dialog->mode);
    case phaseGone:
        return minimized && Is(context, program, false, dialog->mode);
    case phaseAsked:
        return minimized && Is(context, program, dialog->asked == askShow, dialog->last);
    default:
        return !minimized && Is(context, program, dialog->shown, dialog->last);
    }
}

static mwinResult Ask(mwinContext* context, const Program* program, int asked)
{
    return asked >= askHide
               ? mwinWindow_RequestVisible(context, program->dialog, asked == askShow, nullptr)
               : mwinWindow_RequestMode(context, program->dialog, (mwinWindowMode)asked, nullptr);
}

static void Advance(mwinContext* context, Program* program)
{
    const Case* dialog = &s_cases[program->at];
    program->stepMs = GetTickCount64();
    program->asked += 1;
    switch (program->phase)
    {
    case phaseMade:
        CHECK(mwinWindow_RequestMode(context, program->owner, mwin_modeMinimized, nullptr) ==
                  mwin_success,
              "minimize the owner");
        program->phase = phaseGone;
        break;
    case phaseGone:
        program->phase = phaseAsked;
        if (dialog->asked != askNothing)
        {
            CHECK(Ask(context, program, dialog->asked) == mwin_success, "ask the dialog");
            break;
        }
        program->asked -= 1;
        break;
    case phaseAsked:
        CHECK(mwinWindow_RequestMode(context, program->owner, mwin_modeWindowed, nullptr) ==
                  mwin_success,
              "bring the owner back");
        program->phase = phaseBack;
        break;
    default:
        CHECK(mwinDestroyWindow(context, program->owner) == mwin_success, "destroy");
        program->at += 1;
        if (program->at < CASE_COUNT)
        {
            CHECK(Create(context, program) == mwin_success, "the next windows");
        }
        break;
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
        program->answered += event.kind == mwin_eventRequestCompleted &&
                             event.data.completion.outcome == mwin_outcomeDone;
    }
    bool holds = program->answered == program->asked && Holds(context, program);
    if (holds || GetTickCount64() - program->stepMs > STEP_MS)
    {
        static const char* const phases[] = {"made", "owner minimized", "asked", "owner back"};
        HWND hwnd = Handle(context, program->dialog);
        mwinWindowState state = {0};
        (void)!mwinWindow_GetState(context, program->dialog, &state);
        (void)printf("%s: %s, %s: shown %d, mode %d, by its state %d, %d, done %d of %d\n",
                     holds ? "ok" : "WRONG", s_cases[program->at].what, phases[program->phase],
                     IsWindowVisible(hwnd) != 0, (int)ModeOf(hwnd), state.visible, (int)state.mode,
                     program->answered, program->asked);
        CHECK(holds, s_cases[program->at].what);
        Advance(context, program);
    }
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
    return s_failures == 0 ? 0 : 1;
}
