// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A fullscreen window covers its monitor as the monitor's resolution
// changes, while it shows and while it is minimized, by Windows' reading and
// by the program's own state. The test changes the resolution, for as long
// as it runs: Windows sets it back when the process ends.
// So it runs on GitHub's own machines alone, where RUNNER_ENVIRONMENT is
// github-hosted, and never changes the display of someone who runs the tests,
// or a runner of GitHub's, on their own computer.
// Skipped (exit status 77) elsewhere, and where the display has one
// resolution only; CI fails a test that is skipped.

#include "test_harness.h"

#include "maul-window/event.h"
#include "maul-window/native.h"
#include "maul-window/window.h"

#include <stdio.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// How long a step may take, and how long the window has to stay right.
#define DEADLINE_MS 10000u
#define STAYS_MS    300u

typedef enum Phase
{
    phaseMade,
    phaseChanged,
    phaseMinimized,
    phaseBack,
    phaseDone,
} Phase;

typedef struct Program
{
    Phase phase;
    ULONGLONG phaseMs;
    // Since when the window is as it is to be, or 0.
    ULONGLONG rightMs;
    mwinWindowId window;
    DEVMODEW before;
    DEVMODEW other;
} Program;

// Another resolution than the display has now. False when it has none.
static bool FindOther(Program* program)
{
    program->before.dmSize = sizeof(program->before);
    if (!EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &program->before))
    {
        return false;
    }
    DEVMODEW mode = {.dmSize = sizeof(mode)};
    for (DWORD i = 0; EnumDisplaySettingsW(nullptr, i, &mode); i++)
    {
        bool other = mode.dmPelsWidth != program->before.dmPelsWidth &&
                     mode.dmPelsHeight != program->before.dmPelsHeight;
        if (other && mode.dmBitsPerPel == program->before.dmBitsPerPel &&
            ChangeDisplaySettingsW(&mode, CDS_TEST) == DISP_CHANGE_SUCCESSFUL)
        {
            program->other = mode;
            return true;
        }
    }
    return false;
}

static void Change(DEVMODEW* mode)
{
    LONG changed = ChangeDisplaySettingsW(mode, CDS_FULLSCREEN);
    (void)printf("the display at %lu by %lu: %ld\n", mode->dmPelsWidth, mode->dmPelsHeight,
                 changed);
    CHECK(changed == DISP_CHANGE_SUCCESSFUL, "the resolution changed");
}

// Whether the window covers a screen of this size, and says so.
static bool Covers(const mwinWindowState* state, HWND hwnd, const DEVMODEW* mode)
{
    RECT rect = {0};
    GetWindowRect(hwnd, &rect);
    return !IsIconic(hwnd) && state->mode == mwin_modeBorderlessFullscreen && rect.left == 0 &&
           rect.top == 0 && rect.right == (LONG)mode->dmPelsWidth &&
           rect.bottom == (LONG)mode->dmPelsHeight && state->pixelSize.width == mode->dmPelsWidth &&
           state->pixelSize.height == mode->dmPelsHeight;
}

static void Next(Program* program, HWND hwnd)
{
    switch (program->phase)
    {
    case phaseMade:
        Change(&program->other);
        break;
    case phaseChanged:
        PostMessageW(hwnd, WM_SYSCOMMAND, SC_MINIMIZE, 0);
        break;
    case phaseMinimized:
        Change(&program->before);
        PostMessageW(hwnd, WM_SYSCOMMAND, SC_RESTORE, 0);
        break;
    default:
        break;
    }
    program->phase += 1;
    program->phaseMs = GetTickCount64();
    program->rightMs = 0;
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    mwinWindowDef def = mwinDefaultWindowDef();
    def.mode = mwin_modeBorderlessFullscreen;
    program->phaseMs = GetTickCount64();
    return mwinCreateWindow(context, &def, &program->window, nullptr);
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
    bool right = program->phase == phaseMinimized
                     ? IsIconic(hwnd) && state.mode == mwin_modeMinimized
                     : Covers(&state, hwnd,
                              program->phase == phaseChanged ? &program->other : &program->before);
    ULONGLONG now = GetTickCount64();
    program->rightMs = !right ? 0 : program->rightMs == 0 ? now : program->rightMs;
    bool late = now - program->phaseMs > DEADLINE_MS;
    if (!late && (!right || now - program->rightMs < STAYS_MS))
    {
        return mwin_frameContinue;
    }
    if (!right)
    {
        RECT rect = {0};
        GetWindowRect(hwnd, &rect);
        (void)printf("WRONG in phase %d: mode %d, %u by %u by its state, %ld %ld %ld %ld by "
                     "Windows\n",
                     (int)program->phase, (int)state.mode, state.pixelSize.width,
                     state.pixelSize.height, rect.left, rect.top, rect.right, rect.bottom);
    }
    static const char* const what[] = {"fullscreen as it is made",
                                       "it covers the monitor at its new resolution", "minimized",
                                       "and as it comes back, after one more change"};
    CHECK(right, what[program->phase]);
    Next(program, hwnd);
    return program->phase == phaseDone ? mwin_frameStop : mwin_frameContinue;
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
    if (!IsOnCi())
    {
        (void)printf("skipped: it changes the display's resolution, which it does on GitHub's "
                     "machines alone\n");
        // hygiene: the display is the user's own here, and CI fails any skipped test
        return 77;
    }
    if (!FindOther(&program))
    {
        (void)printf("skipped: the display has one resolution only\n");
        // hygiene: a display with one resolution has no change to follow
        return 77;
    }
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success && program.phase == phaseDone, "the program runs");
    ChangeDisplaySettingsW(nullptr, 0);
    return s_failures == 0 ? 0 : 1;
}
