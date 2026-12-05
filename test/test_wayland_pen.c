// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The pen on Wayland, against the test compositor of
// wayland_server.h with the tablet of wayland_tablet_server.h: a pen
// coming near the window moves, hovering without pressure, tilted, with
// the window's cursor shape set for it; it presses down with half the
// pressure, a pressure and tilts past the protocol's ranges are held to
// full pressure and a quarter turn, it clicks its barrel button, and lifts, the button's release
// before the lift; the eraser comes near with its flag and no tilt, and
// leaving while down lifts it; motion alone and coming near alone are
// told; the barrel button held as the pen leaves, its release left out as
// on a change of surface, is let go of, and its late release tells
// nothing; a puck has no tilt and presses fully; a tool removed while
// down, its barrel button held, lets go of the button and lifts; the
// tablet removed troubles nothing, and the pen near a window
// that goes is near no other, a new one in the same slot either. No
// mouse record comes from any of it. Skipped (exit status 77) without
// XDG_RUNTIME_DIR or xkb data.

#include "test_harness.h"
#include "wayland_tablet_server.h"

#include "maul-window/event.h"
#include "maul-window/window.h"

#include <linux/input-event-codes.h>
#include <math.h>
#include <stdio.h>
#include <time.h>

#define DEADLINE_NS 5000000000ull
#define MAX_RECORDS 32

typedef enum Phase
{
    phaseCreate,
    phaseNear,
    phaseDown,
    phaseExcess,
    phaseBarrel,
    phaseUp,
    phaseEraser,
    phaseLeft,
    phaseHover,
    phaseMoved,
    phaseNearOnly,
    phaseHeld,
    phaseHeldLeft,
    phaseLateRelease,
    phaseMouse,
    phaseRemoved,
    phaseGone,
    phaseAgain,
    phaseQuiet,
    phaseDone,
} Phase;

typedef struct Program
{
    TabletServer tablet;
    Phase phase;
    uint64_t startNs;
    mwinWindowId window;
    mwinEvent records[MAX_RECORDS];
    int count;
    int mouseRecords;
    bool timedOut;
} Program;

static Server s_server;

static uint64_t NowNs(void)
{
    struct timespec now;
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec;
}

// The index of the first record of a type, or -1.
static int Find(const Program* program, mwinEventKind type)
{
    for (int i = 0; i < program->count; i++)
    {
        if (program->records[i].kind == type)
        {
            return i;
        }
    }
    return -1;
}

static const mwinPenEvent* PenOf(const Program* program, mwinEventKind type)
{
    int found = Find(program, type);
    return found >= 0 ? &program->records[found].data.pen : nullptr;
}

static bool Near(float a, float b)
{
    return fabsf(a - b) < 0.01f;
}

static TabletChange Change(void)
{
    return (TabletChange){.pressure = -1, .tiltX = (double)NAN, .tiltY = (double)NAN};
}

static bool Ready(const Program* program)
{
    switch (program->phase)
    {
    case phaseCreate:
        return Find(program, mwin_eventWindowCreated) >= 0;
    case phaseNear:
    case phaseEraser:
        return Find(program, mwin_eventPenMoved) >= 0;
    case phaseDown:
        return Find(program, mwin_eventPenDown) >= 0;
    case phaseBarrel:
        // The compositor sees the pen's cursor in its own time.
        return Find(program, mwin_eventPenButtonDown) >= 0 &&
               ServerCursor(&s_server).toolShape == WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT;
    case phaseUp:
    case phaseLeft:
    case phaseRemoved:
        return Find(program, mwin_eventPenUp) >= 0;
    case phaseExcess:
    case phaseHover:
    case phaseMoved:
    case phaseNearOnly:
    case phaseLateRelease:
        return Find(program, mwin_eventPenMoved) >= 0;
    case phaseHeld:
        return Find(program, mwin_eventPenButtonDown) >= 0;
    case phaseHeldLeft:
        return Find(program, mwin_eventPenButtonUp) >= 0;
    case phaseMouse:
        return Find(program, mwin_eventPenDown) >= 0;
    case phaseGone:
        return Find(program, mwin_eventWindowDestroyed) >= 0;
    case phaseAgain:
        return Find(program, mwin_eventWindowCreated) >= 0;
    case phaseQuiet:
        // Long enough for a motion the compositor sent to arrive.
        return NowNs() - program->startNs > 200000000u;
    default:
        return false;
    }
}

// The last phases: motion alone, coming near alone, a puck, a tool and
// the tablet removed, and a window going with a pen near it.
static void AdvanceLast(Program* program, mwinContext* context)
{
    TabletChange change = Change();
    const mwinPenEvent* pen = nullptr;
    switch (program->phase)
    {
    case phaseHover:
        change.moves = true;
        change.x = 2.0;
        change.y = 3.0;
        TabletSend(&program->tablet, tabletPen, change);
        break;
    case phaseMoved:
        pen = PenOf(program, mwin_eventPenMoved);
        CHECK(Near(pen->position.x, 2.0f) && Near(pen->position.y, 3.0f),
              "motion alone moves the pen");
        change.left = true;
        TabletSend(&program->tablet, tabletPen, change);
        change = Change();
        change.near = true;
        TabletSend(&program->tablet, tabletPen, change);
        break;
    case phaseNearOnly:
        pen = PenOf(program, mwin_eventPenMoved);
        CHECK(Near(pen->position.x, 2.0f) && pen->flags == 0, "coming near alone is told");
        change.button = BTN_STYLUS;
        change.pressed = true;
        TabletSend(&program->tablet, tabletPen, change);
        break;
    case phaseHeld:
        pen = PenOf(program, mwin_eventPenButtonDown);
        CHECK(pen->button == mwin_penButtonBarrel && pen->flags == mwin_penBarrel,
              "the barrel button, hovering");
        // Leaving with the button held: a compositor sends no release
        // when the pen goes to another surface.
        change.left = true;
        TabletSend(&program->tablet, tabletPen, change);
        break;
    case phaseHeldLeft:
        pen = PenOf(program, mwin_eventPenButtonUp);
        CHECK(pen->button == mwin_penButtonBarrel && pen->flags == 0,
              "leaving lets go of the barrel button");
        change.near = true;
        change.moves = true;
        change.x = 3.0;
        change.y = 3.0;
        change.button = BTN_STYLUS;
        change.pressed = false;
        TabletSend(&program->tablet, tabletPen, change);
        break;
    case phaseLateRelease:
        CHECK(Find(program, mwin_eventPenButtonUp) < 0 &&
                  PenOf(program, mwin_eventPenMoved)->flags == 0,
              "the button's late release tells nothing");
        change.near = true;
        change.moves = true;
        change.x = 4.0;
        change.y = 4.0;
        change.tiltX = 20.0;
        change.tiltY = 20.0;
        change.down = true;
        change.button = BTN_STYLUS;
        change.pressed = true;
        TabletSend(&program->tablet, tabletMouse, change);
        break;
    case phaseMouse:
        pen = PenOf(program, mwin_eventPenDown);
        CHECK(pen->tiltX == 0.0f && pen->tiltY == 0.0f && pen->pressure == 1.0f &&
                  pen->flags == (mwin_penContact | mwin_penBarrel),
              "a puck: no tilt, and pressing fully without a pressure axis");
        TabletRemoveTool(&program->tablet, tabletMouse);
        break;
    case phaseRemoved:
        CHECK(PenOf(program, mwin_eventPenUp)->flags == 0 &&
                  Find(program, mwin_eventPenButtonUp) >= 0 &&
                  Find(program, mwin_eventPenButtonUp) < Find(program, mwin_eventPenUp),
              "a tool removed while down lets go of its button and lifts");
        TabletRemoveTablet(&program->tablet);
        CHECK(mwinDestroyWindow(context, program->window) == mwin_success,
              "the window goes with the pen near");
        break;
    case phaseGone:
    {
        // A new window takes the slot the gone one had.
        mwinWindowDef def = mwinDefaultWindowDef();
        CHECK(mwinCreateWindow(context, &def, &program->window, nullptr) == mwin_success,
              "a new window");
        break;
    }
    case phaseAgain:
        change.moves = true;
        change.x = 5.0;
        change.y = 5.0;
        TabletSend(&program->tablet, tabletPen, change);
        break;
    default:
        CHECK(Find(program, mwin_eventPenMoved) < 0,
              "the pen near the gone window is near no other");
        break;
    }
}

static void AdvanceLate(Program* program, mwinContext* context)
{
    TabletChange change = Change();
    const mwinPenEvent* pen = nullptr;
    switch (program->phase)
    {
    case phaseUp:
        CHECK(Find(program, mwin_eventPenButtonUp) >= 0 &&
                  Find(program, mwin_eventPenButtonUp) < Find(program, mwin_eventPenUp),
              "the button's release before the lift");
        pen = PenOf(program, mwin_eventPenUp);
        CHECK(pen->flags == 0 && pen->pressure == 0.0f, "lifted: no contact, no barrel");
        change.left = true;
        TabletSend(&program->tablet, tabletPen, change);
        change = Change();
        change.near = true;
        change.moves = true;
        change.x = 5.0;
        change.y = 5.0;
        change.pressure = 0;
        // Tilt from a tool that says it has none is left out.
        change.tiltX = 10.0;
        change.tiltY = 10.0;
        TabletSend(&program->tablet, tabletEraser, change);
        break;
    case phaseEraser:
        pen = PenOf(program, mwin_eventPenMoved);
        CHECK(pen->flags == mwin_penEraser && pen->tiltX == 0.0f && pen->tiltY == 0.0f &&
                  Near(pen->position.x, 5.0f),
              "the eraser near, with its flag and no tilt");
        change.down = true;
        change.pressure = 40000;
        TabletSend(&program->tablet, tabletEraser, change);
        change = Change();
        change.left = true;
        TabletSend(&program->tablet, tabletEraser, change);
        break;
    case phaseLeft:
        CHECK(PenOf(program, mwin_eventPenDown) != nullptr &&
                  PenOf(program, mwin_eventPenDown)->flags == (mwin_penEraser | mwin_penContact) &&
                  PenOf(program, mwin_eventPenUp)->flags == mwin_penEraser,
              "leaving while down lifts the eraser");
        change.near = true;
        change.moves = true;
        change.x = 1.0;
        change.y = 1.0;
        change.pressure = 0;
        TabletSend(&program->tablet, tabletPen, change);
        break;
    default:
        AdvanceLast(program, context);
        break;
    }
}

static void Advance(Program* program, mwinContext* context)
{
    TabletChange change = Change();
    const mwinPenEvent* pen = nullptr;
    switch (program->phase)
    {
    case phaseCreate:
        change.near = true;
        change.moves = true;
        change.x = 10.0;
        change.y = 20.0;
        change.pressure = 0;
        change.tiltX = 30.0;
        change.tiltY = -15.0;
        TabletSend(&program->tablet, tabletPen, change);
        break;
    case phaseNear:
        pen = PenOf(program, mwin_eventPenMoved);
        CHECK(Near(pen->position.x, 10.0f) && Near(pen->position.y, 20.0f) &&
                  pen->pressure == 0.0f && Near(pen->tiltX, 30.0f) && Near(pen->tiltY, -15.0f) &&
                  pen->flags == 0,
              "the pen near: hovering, tilted, without pressure");
        change.down = true;
        change.moves = true;
        change.x = 12.0;
        change.y = 22.0;
        change.pressure = 32768;
        TabletSend(&program->tablet, tabletPen, change);
        break;
    case phaseDown:
        pen = PenOf(program, mwin_eventPenDown);
        CHECK(pen->flags == mwin_penContact && Near(pen->pressure, 0.5f) &&
                  Near(pen->position.x, 12.0f),
              "down with half the pressure");
        change.moves = true;
        change.x = 13.0;
        change.y = 23.0;
        change.pressure = 200000;
        change.tiltX = 200.0;
        change.tiltY = -200.0;
        TabletSend(&program->tablet, tabletPen, change);
        break;
    case phaseExcess:
        pen = PenOf(program, mwin_eventPenMoved);
        CHECK(pen->pressure == 1.0f && pen->tiltX == 90.0f && pen->tiltY == -90.0f,
              "pressure and tilts past their ranges held to full and a quarter turn");
        change.button = BTN_STYLUS;
        change.pressed = true;
        TabletSend(&program->tablet, tabletPen, change);
        break;
    case phaseBarrel:
        pen = PenOf(program, mwin_eventPenButtonDown);
        CHECK(pen->button == 1 && pen->flags == (mwin_penContact | mwin_penBarrel),
              "the barrel button, while in contact");
        change.button = BTN_STYLUS;
        change.pressed = false;
        change.up = true;
        TabletSend(&program->tablet, tabletPen, change);
        break;
    default:
        AdvanceLate(program, context);
        break;
    }
    program->phase += 1;
    program->count = 0;
    program->startNs = NowNs();
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    mwinWindowDef def = mwinDefaultWindowDef();
    program->startNs = NowNs();
    return mwinCreateWindow(context, &def, &program->window, nullptr);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        program->mouseRecords += event.kind == mwin_eventCursorEntered ||
                                         event.kind == mwin_eventCursorMoved ||
                                         event.kind == mwin_eventButtonDown
                                     ? 1
                                     : 0;
        if (program->count < MAX_RECORDS)
        {
            program->records[program->count++] = event;
        }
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
    if (runtime == nullptr || runtime[0] == '\0')
    {
        // hygiene: no Wayland display here is a skip, and CI requires one
        return 77;
    }
    if (!ServerStart(&s_server, "us", ""))
    {
        printf("FAIL: the stand-in compositor did not start\n");
        return 1;
    }
    static Program program;
    TabletAdd(&program.tablet, &s_server);
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success, "the program runs on the test compositor");
    CHECK(!program.timedOut, "every phase completes in time");
    CHECK(program.phase == phaseDone, "every phase ran");
    CHECK(program.mouseRecords == 0, "no mouse record from the tablet");
    ServerStop(&s_server);
    return s_failures == 0 ? 0 : 1;
}
