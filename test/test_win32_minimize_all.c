// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The shell minimizes a window in full screen, one without decoration and a
// decorated one alike, as by Windows + M: the program is told that it is
// minimized, and as the shell brings it back, or its button in the taskbar
// asks it to come, it has its mode, monitor, size and place again.
// It minimizes every window there is, so it runs on GitHub's machines alone.
// Skipped (exit status 77) elsewhere, and where no shell runs.

#include "test_harness.h"

#include "maul-window/event.h"
#include "maul-window/native.h"
#include "maul-window/window.h"

#include <stdio.h>

#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <objbase.h>
#include <shldisp.h>
#include <windows.h>

// How long one step may take, and how long a window is to have been as it is.
#define DEADLINE_MS 8000u
#define STAYS_MS    300u

typedef struct Case
{
    const char* what;
    mwinWindowMode mode;
    mwinWindowStyle style;
} Case;

static const Case s_cases[] = {
    {"fullscreen", mwin_modeBorderlessFullscreen, mwin_styleDecorated | mwin_styleResizable},
    {"fullscreen, no decoration", mwin_modeBorderlessFullscreen, mwin_styleResizable},
    {"no decoration", mwin_modeWindowed, 0},
    {"no decoration, resizable", mwin_modeWindowed, mwin_styleResizable},
    {"custom chrome", mwin_modeWindowed, mwin_styleCustomChrome | mwin_styleResizable},
    {"decorated", mwin_modeWindowed, mwin_styleDecorated},
};
#define CASE_COUNT (sizeof(s_cases) / sizeof(s_cases[0]))

typedef enum Phase
{
    phaseMade,
    phaseAllMinimized,
    phaseBack,
    phaseAllMinimizedAgain,
    phaseBackAgain,
} Phase;

typedef struct Program
{
    IShellDispatch* shell;
    size_t at;
    Phase phase;
    ULONGLONG phaseMs;
    ULONGLONG rightMs;
    mwinWindowId window;
    // Where the window was as it was made.
    RECT rect;
    HMONITOR monitor;
} Program;

static mwinResult Create(mwinContext* context, Program* program)
{
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){320.0f, 200.0f};
    def.mode = s_cases[program->at].mode;
    def.style = s_cases[program->at].style;
    program->phase = phaseMade;
    program->phaseMs = GetTickCount64();
    program->rightMs = 0;
    return mwinCreateWindow(context, &def, &program->window, nullptr);
}

static mwinResult Init(mwinContext* context, void* user)
{
    return Create(context, user);
}

// Whether the window is as the phase is to have it.
static bool IsRight(const Program* program, HWND hwnd, const mwinWindowState* state)
{
    bool minimized =
        program->phase == phaseAllMinimized || program->phase == phaseAllMinimizedAgain;
    if (minimized)
    {
        return IsIconic(hwnd) && state->mode == mwin_modeMinimized;
    }
    RECT rect;
    GetWindowRect(hwnd, &rect);
    bool there = program->phase == phaseMade ||
                 (EqualRect(&rect, &program->rect) &&
                  MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST) == program->monitor);
    return IsWindowVisible(hwnd) && !IsIconic(hwnd) && state->mode == s_cases[program->at].mode &&
           state->visible && there;
}

// Has the shell do the next thing.
static void Next(Program* program, HWND hwnd)
{
    HRESULT done = S_OK;
    switch (program->phase)
    {
    case phaseMade:
        GetWindowRect(hwnd, &program->rect);
        program->monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        done = IShellDispatch_MinimizeAll(program->shell);
        break;
    case phaseAllMinimized:
        done = IShellDispatch_UndoMinimizeALL(program->shell);
        break;
    case phaseBack:
        done = IShellDispatch_MinimizeAll(program->shell);
        break;
    case phaseAllMinimizedAgain:
        // As the taskbar's button does.
        PostMessageW(hwnd, WM_SYSCOMMAND, SC_RESTORE, 0);
        break;
    default:
        break;
    }
    CHECK(SUCCEEDED(done), "the shell was asked");
    program->phase += 1;
    program->phaseMs = GetTickCount64();
    program->rightMs = 0;
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
    }
    mwinNativeHandles handles;
    mwinWindowState state;
    if (mwinWindow_GetNativeHandles(context, program->window, &handles) != mwin_success ||
        mwinWindow_GetState(context, program->window, &state) != mwin_success)
    {
        return mwin_frameContinue;
    }
    HWND hwnd = (HWND)handles.handles.win32.hwnd;
    ULONGLONG now = GetTickCount64();
    bool right = IsRight(program, hwnd, &state);
    program->rightMs = !right ? 0 : program->rightMs == 0 ? now : program->rightMs;
    bool stays = right && now - program->rightMs >= STAYS_MS;
    bool late = now - program->phaseMs > DEADLINE_MS;
    if (!stays && !late)
    {
        return mwin_frameContinue;
    }
    if (!stays)
    {
        RECT rect;
        GetWindowRect(hwnd, &rect);
        (void)printf("WRONG: %s, phase %d: mode %d, visible %d, by Windows minimized %d, visible "
                     "%d, at %ld %ld to %ld %ld, style %08lx\n",
                     s_cases[program->at].what, (int)program->phase, (int)state.mode, state.visible,
                     IsIconic(hwnd) != 0, IsWindowVisible(hwnd) != 0, rect.left, rect.top,
                     rect.right, rect.bottom, (unsigned long)GetWindowLongPtrW(hwnd, GWL_STYLE));
    }
    CHECK(stays, s_cases[program->at].what);
    Next(program, hwnd);
    if (program->phase <= phaseBackAgain)
    {
        return mwin_frameContinue;
    }
    CHECK(mwinDestroyWindow(context, program->window) == mwin_success, "destroy");
    program->at += 1;
    if (program->at == CASE_COUNT)
    {
        return mwin_frameStop;
    }
    CHECK(Create(context, program) == mwin_success, "the next window");
    return mwin_frameContinue;
}

// Whether GitHub runs this, on a machine nobody sits at.
static bool IsOnCi(void)
{
    WCHAR value[32] = {0};
    DWORD length = GetEnvironmentVariableW(L"RUNNER_ENVIRONMENT", value, 32);
    return length > 0 && length < 32 && lstrcmpW(value, L"github-hosted") == 0;
}

int main(void)
{
    static Program program;
    if (!IsOnCi() || GetShellWindow() == nullptr)
    {
        (void)printf("skipped: the desktop is somebody's own, or has no shell\n");
        // hygiene: the windows of a user's own desktop stay as they are; CI's has a shell
        return 77;
    }
    CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)), "COM");
    CHECK(SUCCEEDED(CoCreateInstance(&CLSID_Shell, nullptr, CLSCTX_ALL, &IID_IShellDispatch,
                                     (void**)&program.shell)),
          "the shell");
    if (program.shell == nullptr)
    {
        return 1;
    }
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success, "the program runs");
    CHECK(program.at == CASE_COUNT, "every window tried");
    IShellDispatch_Release(program.shell);
    CoUninitialize();
    return s_failures == 0 ? 0 : 1;
}
