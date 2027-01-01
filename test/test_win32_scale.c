// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A new scale that leaves a window its pixels, as a fullscreen or maximized
// one has them: its size and place in logical units follow the scale, each
// told once, also of one that is minimized and comes back. One minimized
// that does not fill its screen keeps the size it was told until it is back,
// since it may come back with other pixels. The test sends
// WM_DPICHANGED as Windows would, with the window's own rectangle, since a
// display of another scale cannot be had here.

#include "test_harness.h"

#include "maul-window/event.h"
#include "maul-window/native.h"
#include "maul-window/window.h"

#include <stdio.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// How long one step may take.
#define DEADLINE_MS 5000u

typedef struct Case
{
    mwinWindowMode mode;
    bool minimized;
    const char* name;
} Case;

static const Case s_cases[] = {
    {mwin_modeWindowed, false, "windowed"},
    {mwin_modeMaximized, false, "maximized"},
    {mwin_modeBorderlessFullscreen, false, "fullscreen"},
    {mwin_modeBorderlessFullscreen, true, "fullscreen and minimized"},
    {mwin_modeWindowed, true, "windowed and minimized"},
    {mwin_modeMaximized, true, "maximized and minimized"},
};
#define CASE_COUNT (sizeof(s_cases) / sizeof(s_cases[0]))

typedef enum Phase
{
    phaseMade,
    phaseMinimized,
    phaseScaled,
    phaseBack,
} Phase;

typedef struct Program
{
    size_t at;
    Phase phase;
    ULONGLONG phaseMs;
    mwinWindowId window;
    UINT dpi;
    // What was told since the scale changed.
    int scales;
    int sizes;
    int places;
    mwinScaleChange scale;
} Program;

static mwinResult Create(mwinContext* context, Program* program)
{
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){320.0f, 200.0f};
    def.mode = s_cases[program->at].mode;
    program->phase = phaseMade;
    program->phaseMs = GetTickCount64();
    return mwinCreateWindow(context, &def, &program->window, nullptr);
}

static mwinResult Init(mwinContext* context, void* user)
{
    return Create(context, user);
}

// Whether the size and the place in logical units are the pixels' at the
// scale.
static bool Agrees(const mwinWindowState* state, HWND hwnd)
{
    POINT origin = {0, 0};
    bool placed = true;
    if (!IsIconic(hwnd))
    {
        ClientToScreen(hwnd, &origin);
        placed = state->position.x == (float)origin.x / state->scale &&
                 state->position.y == (float)origin.y / state->scale;
    }
    return placed && state->size.width == (float)state->pixelSize.width / state->scale &&
           state->size.height == (float)state->pixelSize.height / state->scale;
}

static void Scale(Program* program, HWND hwnd)
{
    RECT own;
    CHECK(GetWindowRect(hwnd, &own), "the window's rectangle");
    program->dpi = GetDpiForWindow(hwnd) * 2;
    program->scales = program->sizes = program->places = 0;
    (void)SendMessageW(hwnd, WM_DPICHANGED, MAKEWPARAM(program->dpi, program->dpi), (LPARAM)&own);
}

// Whether the window is told its new size only as it comes back.
static bool Waits(const Case* now)
{
    return now->minimized && now->mode != mwin_modeBorderlessFullscreen;
}

static void CheckScaled(const Program* program, const mwinWindowState* state, HWND hwnd)
{
    CHECK(program->scales == 1 && state->scale == (float)program->dpi / 96.0f, "the new scale");
    if (Waits(&s_cases[program->at]))
    {
        CHECK(program->sizes == 0 && program->places == 0, "the size left out while minimized");
        return;
    }
    bool fills = s_cases[program->at].mode != mwin_modeWindowed;
    bool agrees = Agrees(state, hwnd);
    if (!agrees || program->sizes != 1 || program->places > 1)
    {
        (void)printf("WRONG: %s: %.1f by %.1f at %.1f %.1f, %u by %u pixels, scale %.2f; told %d "
                     "sizes, %d places\n",
                     s_cases[program->at].name, (double)state->size.width,
                     (double)state->size.height, (double)state->position.x,
                     (double)state->position.y, state->pixelSize.width, state->pixelSize.height,
                     (double)state->scale, program->sizes, program->places);
    }
    CHECK(agrees, "the size and the place in logical units follow it");
    CHECK(program->sizes == 1 && program->places <= 1, "each told once");
    CHECK(!fills || (program->scale.suggestedSize.width == state->size.width &&
                     program->scale.suggestedSize.height == state->size.height),
          "the size suggested to one that fills the screen is the one it has");
}

// Does what the phase is to do once the window is as it is to be.
static bool Advance(mwinContext* context, Program* program, const mwinWindowState* state, HWND hwnd)
{
    const Case* now = &s_cases[program->at];
    switch (program->phase)
    {
    case phaseMade:
        program->phase = now->minimized ? phaseMinimized : phaseScaled;
        if (now->minimized)
        {
            (void)SendMessageW(hwnd, WM_SYSCOMMAND, SC_MINIMIZE, 0);
        }
        else
        {
            Scale(program, hwnd);
        }
        break;
    case phaseMinimized:
        Scale(program, hwnd);
        program->phase = phaseScaled;
        break;
    case phaseScaled:
        CheckScaled(program, state, hwnd);
        program->phase = phaseBack;
        if (now->minimized)
        {
            (void)SendMessageW(hwnd, WM_SYSCOMMAND, SC_RESTORE, 0);
        }
        break;
    default:
        CHECK(Agrees(state, hwnd) && program->sizes == 1, "and so it is at the end, told once");
        CHECK(mwinDestroyWindow(context, program->window) == mwin_success, "closed");
        program->at += 1;
        return program->at == CASE_COUNT || Create(context, program) != mwin_success;
    }
    program->phaseMs = GetTickCount64();
    return false;
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        program->scales += event.kind == mwin_eventScaleChanged ? 1 : 0;
        program->sizes += event.kind == mwin_eventResized ? 1 : 0;
        program->places += event.kind == mwin_eventMoved ? 1 : 0;
        program->scale = event.kind == mwin_eventScaleChanged ? event.data.scale : program->scale;
    }
    mwinNativeHandles handles;
    mwinWindowState state;
    if (mwinWindow_GetNativeHandles(context, program->window, &handles) != mwin_success ||
        mwinWindow_GetState(context, program->window, &state) != mwin_success)
    {
        return mwin_frameContinue;
    }
    bool minimized = program->phase == phaseMinimized ||
                     (program->phase == phaseScaled && s_cases[program->at].minimized);
    mwinWindowMode mode = minimized ? mwin_modeMinimized : s_cases[program->at].mode;
    bool there = state.created && state.visible && state.mode == mode;
    // What was sent in the frame before is told in this one.
    there = there && (program->phase != phaseScaled || program->scales > 0);
    if (there && Advance(context, program, &state, (HWND)handles.handles.win32.hwnd))
    {
        return mwin_frameStop;
    }
    if (GetTickCount64() - program->phaseMs > DEADLINE_MS)
    {
        (void)printf("timed out: %s, phase %d\n", s_cases[program->at].name, (int)program->phase);
        CHECK(false, "each step in time");
        return mwin_frameStop;
    }
    return mwin_frameContinue;
}

int main(void)
{
    static Program program;
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success && program.at == CASE_COUNT, "every case ran");
    return s_failures == 0 ? 0 : 1;
}
