// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The frame the Wayland backend draws, shared between windows, against
// the test compositor of wayland_server.h with the viewporter:
// - two windows of one scale and theme show the same buffers: one for
//   both captions, one for both sets of buttons, and one clear pixel for
//   every margin;
// - a window with a button under the pointer draws buttons of its own,
//   while the other keeps the shared ones, and takes the shared ones
//   back once the pointer leaves;
// - a window made after every window is destroyed shows the same
//   buffers, which were kept, not drawn again.
// What is not exercised: a window of another scale or theme, which
// draws its own, as the stand-in compositor gives one scale and the
// test one theme.
// Skipped (exit status 77) without XDG_RUNTIME_DIR or xkb data.

#include "test_harness.h"
#include "wayland_server.h"

#include "maul-window/event.h"

#include <stdio.h>
#include <time.h>

#define DEADLINE_NS 5000000000ull
// A window's frame parts, in the order the backend makes them: the
// caption, its buttons, then the four margins.
#define PARTS   6
#define CAPTION 0
#define BUTTONS 1

typedef enum Phase
{
    phaseTwo,
    phaseHover,
    phaseLeft,
    phaseAgain,
    phaseDone,
} Phase;

typedef struct Program
{
    Server* server;
    Phase phase;
    uint64_t startNs;
    mwinWindowId windows[2];
    mwinWindowId third;
    // The buffers the two windows shared.
    struct wl_resource* caption;
    struct wl_resource* buttons;
    struct wl_resource* clear;
    bool timedOut;
} Program;

static uint64_t NowNs(void)
{
    struct timespec now;
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec;
}

// The buffer last attached to a window's part, by the window's order of
// making and the part's.
static struct wl_resource* BufferOf(Server* server, int window, int part)
{
    return ServerSurfaceOf(server, ServerPart(server, window * PARTS + part)).buffer;
}

static bool Ready(const Program* program)
{
    Server* server = program->server;
    Shell shell = ServerShell(server);
    switch (program->phase)
    {
    case phaseTwo:
        return shell.parts == 2 * PARTS && BufferOf(server, 0, CAPTION) != nullptr &&
               BufferOf(server, 1, CAPTION) != nullptr;
    case phaseHover:
        return BufferOf(server, 0, BUTTONS) != program->buttons;
    case phaseLeft:
        return BufferOf(server, 0, BUTTONS) == program->buttons;
    case phaseAgain:
        return shell.parts == 3 * PARTS && BufferOf(server, 2, CAPTION) != nullptr;
    default:
        return false;
    }
}

static void Advance(Program* program, mwinContext* context)
{
    Server* server = program->server;
    switch (program->phase)
    {
    case phaseTwo:
    {
        program->caption = BufferOf(server, 0, CAPTION);
        program->buttons = BufferOf(server, 0, BUTTONS);
        program->clear = BufferOf(server, 0, 2);
        bool margins = true;
        for (int window = 0; window < 2; window++)
        {
            for (int part = 2; part < PARTS; part++)
            {
                margins = margins && BufferOf(server, window, part) == program->clear;
            }
        }
        CHECK(BufferOf(server, 1, CAPTION) == program->caption &&
                  BufferOf(server, 1, BUTTONS) == program->buttons && margins &&
                  program->clear != program->caption && program->buttons != program->caption,
              "two windows show the same caption, buttons and clear margins");
        ServerPointerEnterOn(server, ServerPart(server, BUTTONS), 3 * 28 - 10.0, 10.0);
        break;
    }
    case phaseHover:
        CHECK(BufferOf(server, 1, BUTTONS) == program->buttons &&
                  BufferOf(server, 1, CAPTION) == program->caption,
              "a button under the pointer draws its window's own, and the other keeps the shared");
        ServerPointerLeaveFrom(server, ServerPart(server, BUTTONS));
        break;
    case phaseLeft:
        CHECK(!ServerBufferGone(server, program->buttons),
              "the pointer gone, the window shows the shared buttons again");
        (void)mwinDestroyWindow(context, program->windows[0]);
        (void)mwinDestroyWindow(context, program->windows[1]);
        {
            mwinWindowDef def = mwinDefaultWindowDef();
            CHECK(mwinCreateWindow(context, &def, &program->third, nullptr) == mwin_success,
                  "a third window");
        }
        break;
    case phaseAgain:
        CHECK(BufferOf(server, 2, CAPTION) == program->caption &&
                  BufferOf(server, 2, BUTTONS) == program->buttons &&
                  BufferOf(server, 2, 2) == program->clear &&
                  !ServerBufferGone(server, program->caption) &&
                  !ServerBufferGone(server, program->buttons) &&
                  !ServerBufferGone(server, program->clear),
              "a window made after every one is gone shows the kept buffers");
        break;
    default:
        break;
    }
    program->phase += 1;
    program->startNs = NowNs();
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    mwinWindowDef def = mwinDefaultWindowDef();
    program->startNs = NowNs();
    mwinResult first = mwinCreateWindow(context, &def, &program->windows[0], nullptr);
    return first != mwin_success ? first
                                 : mwinCreateWindow(context, &def, &program->windows[1], nullptr);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
    }
    if (Ready(program))
    {
        Advance(program, context);
    }
    else if (NowNs() - program->startNs > DEADLINE_NS)
    {
        (void)printf("timed out in phase %d\n", (int)program->phase);
        program->timedOut = true;
        return mwin_frameStop;
    }
    else
    {
        struct timespec pause = {0, 500000};
        // hygiene: yields between frames; the wait ends on a report, within the deadline
        (void)nanosleep(&pause, nullptr);
    }
    return program->phase == phaseDone ? mwin_frameStop : mwin_frameContinue;
}

int main(void)
{
    const char* runtime = getenv("XDG_RUNTIME_DIR");
    static Server server;
    if (runtime == nullptr || runtime[0] == '\0')
    {
        // hygiene: no Wayland display here is a skip, and CI requires one
        return 77;
    }
    if (!ServerStart(&server, "us", ""))
    {
        printf("FAIL: the stand-in compositor did not start\n");
        return 1;
    }
    // The caption and margins are stretched pixels only with it.
    ServerAddViewporter(&server);
    static Program program;
    program = (Program){.server = &server};
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success, "the program runs on the test compositor");
    CHECK(!program.timedOut, "every phase completes in time");
    CHECK(program.phase == phaseDone, "every phase ran");
    ServerStop(&server);
    return s_failures == 0 ? 0 : 1;
}
