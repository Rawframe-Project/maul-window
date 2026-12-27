// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// What a window shows on Windows before the program draws, read from the
// screen (a CI runner's desktop), once black and once in the def's color:
// a window made hidden and shown later shows it, and does again once
// hidden and shown; a picture the program drew stays when Windows asks
// for the background again and when the window is minimized and restored;
// and a larger size adds the color asked for since beside it.

#include "test_harness.h"

#include "maul-window/event.h"
#include "maul-window/native.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define DEADLINE_MS 10000u
#define PICTURE     RGB(0, 160, 80)

typedef enum Phase
{
    phaseCreate,
    phaseShown,
    phaseHidden,
    phaseShownAgain,
    phaseMinimized,
    phaseRestored,
    phaseLarger,
    phaseDone,
} Phase;

typedef struct Program
{
    Phase phase;
    ULONGLONG startMs;
    mwinWindowId window;
    mwinRequestId request;
    HWND hwnd;
    // The def's color and the one asked for later, and what the screen
    // then shows.
    uint32_t color;
    uint32_t later;
    COLORREF background;
    COLORREF added;
} Program;

// Whether the request the program waits for was answered, and done.
static bool Answered(const Program* program, mwinContext* context)
{
    bool answered = false;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        if (event.kind == mwin_eventRequestCompleted &&
            event.data.completion.request.index1 == program->request.index1 &&
            event.data.completion.request.generation == program->request.generation)
        {
            CHECK(event.data.completion.outcome == mwin_outcomeDone, "the request done");
            answered = true;
        }
    }
    return answered;
}

// Whether each place of the client area, in pixels, has a color.
static bool Shows(HWND hwnd, const POINT* places, int count, COLORREF color)
{
    HDC device = GetDC(hwnd);
    bool same = device != nullptr;
    for (int i = 0; i < count; i++)
    {
        COLORREF found = GetPixel(device, places[i].x, places[i].y);
        (void)printf("  (%ld, %ld): %06lx\n", places[i].x, places[i].y, found);
        same = same && found == color;
    }
    ReleaseDC(hwnd, device);
    return same;
}

// The first size's client area in the program's color.
static void Draw(HWND hwnd)
{
    RECT client;
    HDC device = GetDC(hwnd);
    HBRUSH brush = CreateSolidBrush(PICTURE);
    CHECK(GetClientRect(hwnd, &client) && FillRect(device, &client, brush) != 0, "a picture");
    DeleteObject(brush);
    ReleaseDC(hwnd, device);
}

// The corners and the middle of the first size.
static const POINT s_places[] = {{0, 0}, {200, 150}, {399, 299}};

static void CheckPicture(HWND hwnd)
{
    Draw(hwnd);
    CHECK(RedrawWindow(hwnd, nullptr, nullptr,
                       RDW_INVALIDATE | RDW_ERASE | RDW_ERASENOW | RDW_UPDATENOW),
          "Windows asks for the background again");
    CHECK(Shows(hwnd, s_places, 3, PICTURE), "the picture stays");
}

// What the window shows, then the next change of it: hidden, shown,
// minimized and restored.
static void Step(Program* program, mwinContext* context)
{
    mwinRequestId* request = &program->request;
    mwinResult asked = mwin_success;
    switch (program->phase)
    {
    case phaseShown:
        CHECK(Shows(program->hwnd, s_places, 3, program->background),
              "a window shown later in its background before its picture");
        asked = mwinWindow_RequestVisible(context, program->window, false, request);
        break;
    case phaseHidden:
        asked = mwinWindow_RequestVisible(context, program->window, true, request);
        break;
    case phaseShownAgain:
        CHECK(Shows(program->hwnd, s_places, 3, program->background),
              "its background once hidden and shown again");
        CheckPicture(program->hwnd);
        asked = mwinWindow_RequestMode(context, program->window, mwin_modeMinimized, request);
        break;
    case phaseMinimized:
        asked = mwinWindow_RequestMode(context, program->window, mwin_modeWindowed, request);
        break;
    default:
        CHECK(Shows(program->hwnd, s_places, 3, PICTURE), "the picture stays through a minimize");
        CHECK(mwinWindow_RequestBackground(context, program->window, program->later, nullptr) ==
                  mwin_success,
              "another background");
        asked =
            mwinWindow_RequestSize(context, program->window, (mwinSize){600.0f, 400.0f}, request);
        break;
    }
    CHECK(asked == mwin_success, "the next change asked for");
}

static void Advance(Program* program, mwinContext* context)
{
    if (program->phase == phaseCreate)
    {
        mwinNativeHandles handles;
        CHECK(mwinWindow_GetNativeHandles(context, program->window, &handles) == mwin_success,
              "the window's HWND");
        program->hwnd = handles.handles.win32.hwnd;
        CHECK(mwinWindow_RequestVisible(context, program->window, true, &program->request) ==
                  mwin_success,
              "shown later");
    }
    else if (program->phase < phaseLarger)
    {
        Step(program, context);
    }
    else
    {
        static const POINT added[] = {{599, 0}, {500, 200}, {100, 350}, {599, 399}};
        CHECK(Shows(program->hwnd, added, 4, program->added),
              "what a larger size adds is the background asked for since");
    }
    program->phase += 1;
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    program->startMs = GetTickCount64();
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){400.0f, 300.0f};
    // Nothing of the desktop's may cover the places read.
    def.style |= mwin_styleAlwaysOnTop;
    def.visible = false;
    def.background = program->color;
    return mwinCreateWindow(context, &def, &program->window, &program->request);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    if (Answered(program, context))
    {
        Advance(program, context);
    }
    bool late = GetTickCount64() - program->startMs > DEADLINE_MS;
    return program->phase == phaseDone || late ? mwin_frameStop : mwin_frameContinue;
}

int main(void)
{
    static Program programs[] = {
        {.background = RGB(0, 0, 0), .later = 0x336699FFu, .added = RGB(0x33, 0x66, 0x99)},
        {.color = 0xA9A2A3FFu, .background = RGB(0xA9, 0xA2, 0xA3), .added = RGB(0, 0, 0)}};
    for (int i = 0; i < 2; i++)
    {
        mwinAppDef def = mwinDefaultAppDef();
        def.init = Init;
        def.frame = Frame;
        def.user = &programs[i];
        CHECK(mwinRun(&def) == mwin_success && programs[i].phase == phaseDone, "the program runs");
    }
    return s_failures == 0 ? 0 : 1;
}
