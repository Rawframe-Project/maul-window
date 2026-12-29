// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Windows made hidden with a mode, read back from Windows: each stays
// hidden, shows maximized or minimized as its def asked, and so again once
// hidden and shown. A mode asked for before the first showing is the one
// it has from then on.

#include "test_harness.h"

#include "maul-window/event.h"
#include "maul-window/native.h"
#include "maul-window/window.h"

#include <stdio.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define DEADLINE_MS 20000u

// A window's def mode, whether another mode is asked for while it is
// hidden, and what it then is.
typedef struct Case
{
    mwinWindowMode mode;
    bool restored;
    mwinWindowMode shown;
    const char* what;
} Case;

static const Case s_cases[] = {
    {mwin_modeMaximized, false, mwin_modeMaximized, "made maximized"},
    {mwin_modeMinimized, false, mwin_modeMinimized, "made minimized"},
    {mwin_modeWindowed, false, mwin_modeWindowed, "made windowed"},
    {mwin_modeMaximized, true, mwin_modeWindowed, "made maximized, then asked to be windowed"},
};
#define CASE_COUNT (sizeof(s_cases) / sizeof(s_cases[0]))

typedef enum Phase
{
    phaseCreated,
    phaseRestored,
    phaseShown,
    phaseHidden,
    phaseShownAgain,
} Phase;

typedef struct Program
{
    ULONGLONG startMs;
    size_t at;
    Phase phase;
    mwinWindowId window;
    mwinRequestId request;
} Program;

static mwinWindowMode ModeOf(HWND hwnd)
{
    return IsIconic(hwnd)   ? mwin_modeMinimized
           : IsZoomed(hwnd) ? mwin_modeMaximized
                            : mwin_modeWindowed;
}

static mwinResult Create(mwinContext* context, Program* program)
{
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){320.0f, 200.0f};
    def.mode = s_cases[program->at].mode;
    def.visible = false;
    program->phase = phaseCreated;
    return mwinCreateWindow(context, &def, &program->window, &program->request);
}

static void AskVisible(mwinContext* context, Program* program, bool visible)
{
    CHECK(mwinWindow_RequestVisible(context, program->window, visible, &program->request) ==
              mwin_success,
          "the visibility asked for");
}

static void CheckShown(HWND hwnd, const Case* window)
{
    (void)printf("%s: shown %d, mode %d\n", window->what, IsWindowVisible(hwnd), (int)ModeOf(hwnd));
    CHECK(IsWindowVisible(hwnd) && ModeOf(hwnd) == window->shown, window->what);
}

static void Advance(mwinContext* context, Program* program)
{
    mwinNativeHandles handles;
    CHECK(mwinWindow_GetNativeHandles(context, program->window, &handles) == mwin_success,
          "the window's handle");
    HWND hwnd = (HWND)handles.handles.win32.hwnd;
    const Case* window = &s_cases[program->at];
    switch (program->phase)
    {
    case phaseCreated:
        CHECK(!IsWindowVisible(hwnd), "made hidden");
        if (window->restored)
        {
            CHECK(mwinWindow_RequestMode(context, program->window, mwin_modeWindowed,
                                         &program->request) == mwin_success,
                  "a mode asked for");
            program->phase = phaseRestored;
            return;
        }
        AskVisible(context, program, true);
        program->phase = phaseShown;
        break;
    case phaseRestored:
        AskVisible(context, program, true);
        program->phase = phaseShown;
        break;
    case phaseShown:
        CheckShown(hwnd, window);
        AskVisible(context, program, false);
        program->phase = phaseHidden;
        break;
    case phaseHidden:
        CHECK(!IsWindowVisible(hwnd), "hidden again");
        AskVisible(context, program, true);
        program->phase = phaseShownAgain;
        break;
    default:
        CheckShown(hwnd, window);
        CHECK(mwinDestroyWindow(context, program->window) == mwin_success, "destroy");
        program->at += 1;
        if (program->at < CASE_COUNT)
        {
            CHECK(Create(context, program) == mwin_success, "the next window");
        }
        break;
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
