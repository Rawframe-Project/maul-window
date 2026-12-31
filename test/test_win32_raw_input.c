// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A program that registered Raw Input for a mouse and a gamepad itself,
// read back from Windows' own list of the process's registrations:
// - the gamepad's is the library's while a context runs, and the mouse's
//   while a window captures the cursor, and not longer;
// - each is the program's again after, with its flags and its window: at
//   the capture's end, as the last capturing window goes, and as the
//   context stops; and it hears of the devices there again, as Windows
//   tells a registration that asked for it;
// - one the program made anew meanwhile is left alone, and one whose
//   window has gone is only removed.

#include "test_harness.h"

#include "maul-window/event.h"
#include "maul-window/input.h"
#include "maul-window/window.h"

#include <stdio.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define STEP_MS  5000u
#define PAGE     0x01
#define MOUSE    0x02
#define JOYSTICK 0x04
#define GAMEPAD  0x05

// Windows lists the first of the flags alone.
#define FLAGS (RIDEV_INPUTSINK | RIDEV_DEVNOTIFY)

// Whose a registration is.
typedef enum Owner
{
    ownerNone,
    ownerProgram,
    ownerLibrary,
} Owner;

// What a step asks for, and whose the mouse is once it is answered.
typedef struct Step
{
    int window;
    mwinCursorMode mode;
    bool destroys;
    bool registersAnew;
    Owner mouse;
    // The program hears of the mice there again.
    bool hears;
    const char* what;
} Step;

static const Step s_steps[] = {
    {0, mwin_cursorHidden, false, false, ownerProgram, false, "a hidden cursor takes nothing"},
    {0, mwin_cursorCaptured, false, false, ownerLibrary, false, "a capture takes the mouse"},
    {0, mwin_cursorVisible, false, false, ownerProgram, true, "its end gives the mouse back"},
    {0, mwin_cursorCaptured, false, false, ownerLibrary, false, "a second capture takes it again"},
    {1, mwin_cursorCaptured, false, false, ownerLibrary, false, "another window captures too"},
    {0, mwin_cursorVisible, false, false, ownerLibrary, false, "one of two captures ends"},
    {1, mwin_cursorCaptured, true, false, ownerProgram, true, "the last capturing window goes"},
    {0, mwin_cursorCaptured, false, false, ownerLibrary, false, "a third capture"},
    {0, mwin_cursorVisible, false, true, ownerProgram, true,
     "the program registered anew meanwhile"},
    {0, mwin_cursorCaptured, false, false, ownerLibrary, false,
     "a capture until the program stops"},
};
#define STEP_COUNT (sizeof(s_steps) / sizeof(s_steps[0]))

typedef struct Program
{
    HWND own;
    // The mice its own window was told of when it registered them, 0 on a
    // machine with none, and since the step began.
    int mice;
    int told;
    mwinWindowId windows[2];
    size_t at;
    ULONGLONG stepMs;
    int asked;
    int answered;
    bool made;
    // The program's own window goes while the cursor is captured.
    bool losesOwn;
} Program;

static LRESULT CALLBACK Own(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    Program* program = (Program*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (program != nullptr && message == WM_INPUT_DEVICE_CHANGE)
    {
        program->told += wParam == GIDC_ARRIVAL;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

static bool Register(USHORT usage, DWORD flags, HWND target)
{
    RAWINPUTDEVICE device = {PAGE, usage, flags, target};
    return RegisterRawInputDevices(&device, 1, sizeof(device)) != 0;
}

static Owner OwnerOf(const Program* program, USHORT usage)
{
    RAWINPUTDEVICE devices[16];
    UINT room = 16;
    UINT count = GetRegisteredRawInputDevices(devices, &room, sizeof(devices[0]));
    for (UINT i = 0; count != (UINT)-1 && i < count; i++)
    {
        if (devices[i].usUsagePage == PAGE && devices[i].usUsage == usage)
        {
            return devices[i].hwndTarget == program->own && devices[i].dwFlags == RIDEV_INPUTSINK
                       ? ownerProgram
                       : ownerLibrary;
        }
    }
    return ownerNone;
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    // Built without gamepads, the library takes none.
    bool pads = OwnerOf(program, JOYSTICK) == ownerLibrary;
    CHECK(OwnerOf(program, GAMEPAD) == (pads ? ownerLibrary : ownerProgram),
          "the gamepads are the library's while a context runs");
    CHECK(OwnerOf(program, MOUSE) == ownerProgram, "the mouse is the program's until a capture");
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){320.0f, 200.0f};
    mwinResult made = mwinCreateWindow(context, &def, &program->windows[0], nullptr);
    program->stepMs = GetTickCount64();
    return made == mwin_success ? mwinCreateWindow(context, &def, &program->windows[1], nullptr)
                                : made;
}

// Asks for what the step at hand wants.
static void Ask(mwinContext* context, Program* program)
{
    const Step* step = &s_steps[program->at];
    mwinWindowId window = program->windows[step->window];
    program->asked = step->destroys ? 0 : 1;
    program->answered = 0;
    program->told = 0;
    program->stepMs = GetTickCount64();
    if (step->registersAnew)
    {
        CHECK(Register(MOUSE, FLAGS, program->own), "the program registers the mouse anew");
    }
    if (step->destroys)
    {
        (void)mwinDestroyWindow(context, window);
        return;
    }
    CHECK(mwinWindow_RequestCursorMode(context, window, step->mode, nullptr) == mwin_success,
          step->what);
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
    bool late = GetTickCount64() - program->stepMs > STEP_MS;
    if (!program->made)
    {
        // The two windows.
        program->made = program->answered == 2;
        if (program->made)
        {
            Ask(context, program);
        }
        return late ? mwin_frameStop : mwin_frameContinue;
    }
    const Step* step = &s_steps[program->at];
    Owner mouse = OwnerOf(program, MOUSE);
    bool holds = program->answered == program->asked && mouse == step->mouse &&
                 (!step->hears || program->told >= program->mice);
    if (!holds && !late)
    {
        return mwin_frameContinue;
    }
    (void)printf("%s: %s: the mouse %d, told of %d mice of %d\n", holds ? "ok" : "WRONG",
                 step->what, (int)mouse, program->told, program->mice);
    CHECK(holds, step->what);
    program->at += 1;
    if (program->at == STEP_COUNT)
    {
        if (program->losesOwn)
        {
            CHECK(DestroyWindow(program->own), "the program's own window goes");
        }
        return mwin_frameStop;
    }
    Ask(context, program);
    return mwin_frameContinue;
}

// The program's own window, and its registrations.
static void Prepare(Program* program)
{
    program->own = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                                   GetModuleHandleW(nullptr), nullptr);
    SetWindowLongPtrW(program->own, GWLP_USERDATA, (LONG_PTR)program);
    SetWindowLongPtrW(program->own, GWLP_WNDPROC, (LONG_PTR)Own);
    CHECK(Register(MOUSE, FLAGS, program->own), "the program registers a mouse of its own");
    // Windows posts what is there within the registration.
    MSG message;
    while (PeekMessageW(&message, program->own, 0, 0, PM_REMOVE))
    {
        DispatchMessageW(&message);
    }
    program->mice = program->told;
    CHECK(Register(GAMEPAD, FLAGS, program->own), "and a gamepad");
    CHECK(OwnerOf(program, MOUSE) == ownerProgram && OwnerOf(program, GAMEPAD) == ownerProgram,
          "Windows lists both");
}

static void RunOnce(bool losesOwn)
{
    Program program = {.losesOwn = losesOwn};
    Prepare(&program);
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success && program.at == STEP_COUNT, "the program runs");
    Owner left = losesOwn ? ownerNone : ownerProgram;
    CHECK(OwnerOf(&program, MOUSE) == left, "the mouse after the run");
    CHECK(OwnerOf(&program, GAMEPAD) == left, "the gamepad after the run");
    CHECK(OwnerOf(&program, JOYSTICK) == ownerNone, "nothing stays where nothing was");
    if (!losesOwn)
    {
        CHECK(Register(MOUSE, RIDEV_REMOVE, nullptr) && Register(GAMEPAD, RIDEV_REMOVE, nullptr) &&
                  DestroyWindow(program.own),
              "the program lets go of its own");
    }
}

int main(void)
{
    RunOnce(false);
    RunOnce(true);
    return s_failures == 0 ? 0 : 1;
}
