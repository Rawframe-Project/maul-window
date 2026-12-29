// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Windows made hidden with a mode, or asked for one while they are hidden,
// read back from Windows and from the program's own state: each has the
// mode and stays hidden, is maximized, minimized, windowed or over the
// whole monitor once it shows, and so again once hidden and shown. Asked
// for another mode after that, hidden again, it shows in that one, and
// windowed is where and as large as it was made. The same for windows made
// visible, which are told to be shown in every mode.

#include "test_harness.h"

#include "maul-window/event.h"
#include "maul-window/native.h"
#include "maul-window/window.h"

#include <stdio.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define DEADLINE_MS 20000u

// A window's def mode, the mode asked for while it is hidden (-1 for none),
// and the one it is to show in.
typedef struct Case
{
    mwinWindowMode mode;
    int asked;
    mwinWindowMode shown;
    const char* what;
    // Made visible, and the mode asked for as it is hidden again at last.
    bool visible;
    mwinWindowMode last;
} Case;

static const Case s_cases[] = {
    {mwin_modeMaximized, -1, mwin_modeMaximized, "made maximized", false, mwin_modeWindowed},
    {mwin_modeMinimized, -1, mwin_modeMinimized, "made minimized", false, mwin_modeWindowed},
    {mwin_modeWindowed, -1, mwin_modeWindowed, "made windowed", false, mwin_modeWindowed},
    {mwin_modeBorderlessFullscreen, -1, mwin_modeBorderlessFullscreen, "made fullscreen", false,
     mwin_modeWindowed},
    {mwin_modeMaximized, mwin_modeWindowed, mwin_modeWindowed, "maximized, asked windowed", false,
     mwin_modeWindowed},
    {mwin_modeWindowed, mwin_modeMaximized, mwin_modeMaximized, "windowed, asked maximized", false,
     mwin_modeWindowed},
    {mwin_modeWindowed, mwin_modeMinimized, mwin_modeMinimized, "windowed, asked minimized", false,
     mwin_modeWindowed},
    {mwin_modeWindowed, mwin_modeBorderlessFullscreen, mwin_modeBorderlessFullscreen,
     "windowed, asked fullscreen", false, mwin_modeWindowed},
    {mwin_modeBorderlessFullscreen, mwin_modeWindowed, mwin_modeWindowed,
     "fullscreen, asked windowed", false, mwin_modeWindowed},
    {mwin_modeBorderlessFullscreen, mwin_modeMaximized, mwin_modeMaximized,
     "fullscreen, asked maximized", false, mwin_modeWindowed},
    {mwin_modeMinimized, -1, mwin_modeMinimized, "minimized, at last fullscreen", false,
     mwin_modeBorderlessFullscreen},
    {mwin_modeWindowed, -1, mwin_modeWindowed, "visible", true, mwin_modeMaximized},
    {mwin_modeMaximized, -1, mwin_modeMaximized, "visible, maximized", true, mwin_modeMinimized},
    {mwin_modeMinimized, -1, mwin_modeMinimized, "visible, minimized", true, mwin_modeMaximized},
    {mwin_modeBorderlessFullscreen, -1, mwin_modeBorderlessFullscreen, "visible, fullscreen", true,
     mwin_modeMinimized},
};
#define CASE_COUNT (sizeof(s_cases) / sizeof(s_cases[0]))

typedef enum Phase
{
    phaseCreated,
    phaseAsked,
    phaseShown,
    phaseHidden,
    phaseShownAgain,
    phaseHiddenAgain,
    phaseLast,
    phaseLastShown,
} Phase;

typedef struct Program
{
    ULONGLONG startMs;
    size_t at;
    Phase phase;
    mwinWindowId window;
    mwinRequestId request;
    // The window's rectangle as it was made, windowed.
    RECT made;
} Program;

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
    def.mode = s_cases[program->at].mode;
    def.visible = s_cases[program->at].visible;
    program->phase = def.visible ? phaseShown : phaseCreated;
    return mwinCreateWindow(context, &def, &program->window, &program->request);
}

static void Ask(mwinResult asked, Program* program, Phase next)
{
    CHECK(asked == mwin_success, "asked for");
    program->phase = next;
}

// The window hidden or shown, in a mode by the program's state, and by
// Windows once it shows.
static void Check(mwinContext* context, const Program* program, HWND hwnd, bool shown,
                  mwinWindowMode mode)
{
    static const char* const phases[] = {"made",  "asked",        "shown", "hidden",
                                         "again", "hidden again", "last",  "last shown"};
    mwinWindowState state;
    CHECK(mwinWindow_GetState(context, program->window, &state) == mwin_success, "its state");
    bool visible = IsWindowVisible(hwnd) != 0;
    bool right = visible == shown && state.visible == shown && state.mode == mode &&
                 (!shown || ModeOf(hwnd) == mode);
    (void)printf("%s: %s, %s: shown %d, mode %d, by Windows %d\n", right ? "ok" : "WRONG",
                 s_cases[program->at].what, phases[program->phase], visible, (int)state.mode,
                 (int)ModeOf(hwnd));
    CHECK(right, s_cases[program->at].what);
}

static void Advance(mwinContext* context, Program* program)
{
    mwinNativeHandles handles;
    CHECK(mwinWindow_GetNativeHandles(context, program->window, &handles) == mwin_success,
          "the window's handle");
    HWND hwnd = (HWND)handles.handles.win32.hwnd;
    const Case* window = &s_cases[program->at];
    mwinWindowId id = program->window;
    mwinRequestId* request = &program->request;
    switch (program->phase)
    {
    case phaseCreated:
        Check(context, program, hwnd, false, window->mode);
        GetWindowRect(hwnd, &program->made);
        if (window->asked >= 0)
        {
            Ask(mwinWindow_RequestMode(context, id, (mwinWindowMode)window->asked, request),
                program, phaseAsked);
            break;
        }
        Ask(mwinWindow_RequestVisible(context, id, true, request), program, phaseShown);
        break;
    case phaseAsked:
    case phaseHidden:
        Check(context, program, hwnd, false, window->shown);
        Ask(mwinWindow_RequestVisible(context, id, true, request), program,
            program->phase == phaseAsked ? phaseShown : phaseShownAgain);
        break;
    case phaseShown:
    case phaseShownAgain:
        Check(context, program, hwnd, true, window->shown);
        Ask(mwinWindow_RequestVisible(context, id, false, request), program,
            program->phase == phaseShown ? phaseHidden : phaseHiddenAgain);
        break;
    case phaseHiddenAgain:
        Check(context, program, hwnd, false, window->shown);
        Ask(mwinWindow_RequestMode(context, id, window->last, request), program, phaseLast);
        break;
    case phaseLast:
        Check(context, program, hwnd, false, window->last);
        Ask(mwinWindow_RequestVisible(context, id, true, request), program, phaseLastShown);
        break;
    default:
    {
        Check(context, program, hwnd, true, window->last);
        RECT rect;
        GetWindowRect(hwnd, &rect);
        // One made fullscreen was read as that, one made visible not at all.
        CHECK(window->mode == mwin_modeBorderlessFullscreen || window->visible ||
                  window->last != mwin_modeWindowed || EqualRect(&rect, &program->made),
              "windowed, where and as large as it was made");
        CHECK(mwinDestroyWindow(context, program->window) == mwin_success, "destroy");
        program->at += 1;
        if (program->at < CASE_COUNT)
        {
            CHECK(Create(context, program) == mwin_success, "the next window");
        }
        break;
    }
    }
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    program->startMs = GetTickCount64();
    return Create(context, program);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    bool answered = false;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        const mwinCompletion* completion = &event.data.completion;
        if (event.kind == mwin_eventRequestCompleted &&
            completion->request.index1 == program->request.index1 &&
            completion->request.generation == program->request.generation)
        {
            CHECK(completion->outcome == mwin_outcomeDone, "a request done");
            answered = true;
        }
    }
    if (answered)
    {
        Advance(context, program);
    }
    bool late = GetTickCount64() - program->startMs > DEADLINE_MS;
    return program->at == CASE_COUNT || late ? mwin_frameStop : mwin_frameContinue;
}

int main(void)
{
    static Program program;
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success, "the program runs");
    CHECK(program.at == CASE_COUNT, "every window shown");
    return s_failures == 0 ? 0 : 1;
}
