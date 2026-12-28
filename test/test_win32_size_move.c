// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The end of the loop Windows runs while a window is sized, with nobody
// to let the window go: a window destroyed from a frame inside the loop
// ends it, and the program's frames go on outside; a program that stops
// from such a frame ends at once. Windows says whether its loop runs
// (GetGUIThreadInfo).

#include "test_harness.h"

#include "maul-window/event.h"
#include "maul-window/native.h"
#include "maul-window/window.h"

#include <stdio.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define DEADLINE_MS 20000u
// What the loop's end may take, far more than a message's way.
#define AT_ONCE_MS 2000u
// The bottom right corner, as the frame's hit test names it to SC_SIZE.
#define BOTTOM_RIGHT 8

typedef enum Phase
{
    phaseShown,
    phaseSizing,
    phaseDestroyed,
    phaseShownAgain,
    phaseSizingAgain,
    phaseStopped,
} Phase;

typedef struct Program
{
    Phase phase;
    mwinWindowId window;
    bool shown;
    ULONGLONG startMs;
    // When the frame inside the loop destroyed the window or stopped.
    ULONGLONG askedMs;
    bool timedOut;
} Program;

static bool Sizing(void)
{
    GUITHREADINFO info = {.cbSize = sizeof(info)};
    return GetGUIThreadInfo(GetCurrentThreadId(), &info) && (info.flags & GUI_INMOVESIZE) != 0;
}

static mwinResult Create(mwinContext* context, Program* program)
{
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){320.0f, 240.0f};
    program->shown = false;
    return mwinCreateWindow(context, &def, &program->window, nullptr);
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    program->startMs = GetTickCount64();
    return Create(context, program);
}

// Starts sizing the window as its system menu does.
static bool StartSizing(mwinContext* context, const Program* program)
{
    mwinNativeHandles handles;
    return mwinWindow_GetNativeHandles(context, program->window, &handles) == mwin_success &&
           PostMessageW((HWND)handles.handles.win32.hwnd, WM_SYSCOMMAND, SC_SIZE | BOTTOM_RIGHT, 0);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        program->shown |= event.kind == mwin_eventShown;
    }
    if (GetTickCount64() - program->startMs > DEADLINE_MS)
    {
        program->timedOut = true;
        printf("timed out in phase %d, sizing %d\n", (int)program->phase, Sizing());
        return mwin_frameStop;
    }
    switch (program->phase)
    {
    case phaseShown:
    case phaseShownAgain:
        if (program->shown)
        {
            CHECK(StartSizing(context, program), "sizing asked for");
            program->phase += 1;
        }
        break;
    case phaseSizing:
        if (Sizing())
        {
            program->askedMs = GetTickCount64();
            CHECK(mwinDestroyWindow(context, program->window) == mwin_success, "destroyed");
            program->phase += 1;
        }
        break;
    case phaseDestroyed:
        CHECK(!Sizing(), "a destroyed window is sized no more");
        CHECK(GetTickCount64() - program->askedMs < AT_ONCE_MS, "the frames go on at once");
        CHECK(Create(context, program) == mwin_success, "another window");
        program->phase += 1;
        break;
    case phaseSizingAgain:
        if (Sizing())
        {
            program->askedMs = GetTickCount64();
            program->phase += 1;
            return mwin_frameStop;
        }
        break;
    default:
        break;
    }
    return mwin_frameContinue;
}

int main(void)
{
    static Program program;
    setvbuf(stdout, nullptr, _IONBF, 0);
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success, "the program runs");
    CHECK(!program.timedOut && program.phase == phaseStopped, "every phase came in time");
    ULONGLONG took = GetTickCount64() - program.askedMs;
    printf("the program ended %llu ms after its stop\n", took);
    CHECK(took < AT_ONCE_MS, "a program that stops while a window is sized ends at once");
    return s_failures == 0 ? 0 : 1;
}
