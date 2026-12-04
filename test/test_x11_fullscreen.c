// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Borderless fullscreen on a chosen monitor on the X11 backend, against
// a window manager that the test stands in for: its check window names
// itself, it listens on the root window and answers a _NET_WM_STATE
// message by setting or deleting the window's fullscreen state. A RandR
// monitor of the test's, apart from the screen, asked for moves the
// window into it before the state is asked for, and the request is done
// with the window fullscreen there; asked for the server's own monitor
// next, the window leaves its fullscreen state first, moves back, and
// is fullscreen again. Skipped (exit status 77) without DISPLAY or
// RandR 1.5.

#include "test_harness.h"
#include "x11_display.h"

#include "maul-window/event.h"
#include "maul-window/monitor.h"
#include "maul-window/native.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/uio.h>
#include <time.h>
#include <xcb/randr.h>
#include <xcb/xcb.h>
#include <xcb/xcbext.h>

#define DEADLINE_NS 5000000000ull
#define NAME        "MAUL-TEST-FULL"
#define MAX_ACTIONS 8

enum
{
    atomState,
    atomFullscreen,
    atomCheck,
    atomCount,
};

typedef enum Phase
{
    phaseCreate,
    phaseAdded,
    phaseOnTest,
    phaseBack,
    phaseDone,
} Phase;

typedef struct Program
{
    xcb_connection_t* connection;
    xcb_window_t root;
    xcb_atom_t name;
    xcb_atom_t atoms[atomCount];
    // The width of the X server's screen, where the test's monitor
    // begins.
    int16_t width;
    Phase phase;
    uint64_t startNs;
    mwinWindowId window;
    xcb_window_t handle;
    mwinMonitorId test;
    mwinMonitorId server;
    mwinRequestId request;
    // The request's outcome, -1 before it is answered.
    int outcome;
    // The actions of the fullscreen messages since the phase began.
    uint32_t actions[MAX_ACTIONS];
    int actionCount;
    bool timedOut;
} Program;

static uint64_t NowNs(void)
{
    struct timespec now;
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec;
}

// Sets the test's monitor, not tied to any output, as xrandr
// --setmonitor does; built here as test_x11_monitor.c says why.
static void SetMonitor(Program* program, int16_t x, uint16_t width, uint16_t height)
{
    static const xcb_protocol_request_t request = {2, &xcb_randr_id, XCB_RANDR_SET_MONITOR, 1};
    struct
    {
        uint8_t major;
        uint8_t minor;
        uint16_t length;
        xcb_window_t window;
    } head = {0, 0, 0, program->root};
    xcb_randr_monitor_info_t info = {
        .name = program->name,
        .x = x,
        .y = 0,
        .width = width,
        .height = height,
        .width_in_millimeters = 100,
        .height_in_millimeters = 60,
    };
    struct iovec parts[4] = {
        [2] = {&head, sizeof(head)},
        [3] = {&info, sizeof(info)},
    };
    (void)xcb_send_request(program->connection, 0, parts + 2, &request);
    xcb_flush(program->connection);
}

static bool Same(mwinMonitorId a, mwinMonitorId b)
{
    return memcmp(&a, &b, sizeof(a)) == 0;
}

// The test's monitor and the server's among the connected ones.
static bool FindMonitors(Program* program, const mwinContext* context)
{
    mwinMonitorId monitors[8];
    size_t count = 0;
    if (mwinContext_GetMonitors(context, monitors, 8, &count) != mwin_success)
    {
        return false;
    }
    bool found = false;
    for (size_t i = 0; i < count; i++)
    {
        mwinMonitorInfo info;
        if (mwinMonitor_GetInfo(context, monitors[i], &info) != mwin_success)
        {
            continue;
        }
        if (info.nameLength == strlen(NAME) && memcmp(info.name, NAME, strlen(NAME)) == 0)
        {
            program->test = monitors[i];
            found = true;
        }
        else
        {
            program->server = monitors[i];
        }
    }
    return found && program->server.index1 != 0;
}

// The stand-in window manager: a fullscreen message's action recorded
// and carried out on the window's _NET_WM_STATE.
static void Manage(Program* program)
{
    xcb_generic_event_t* got = nullptr;
    while ((got = xcb_poll_for_event(program->connection)) != nullptr)
    {
        const xcb_client_message_event_t* message = (const xcb_client_message_event_t*)got;
        if ((got->response_type & 0x7F) == XCB_CLIENT_MESSAGE &&
            message->window == program->handle && message->type == program->atoms[atomState] &&
            message->data.data32[1] == program->atoms[atomFullscreen])
        {
            uint32_t action = message->data.data32[0];
            if (program->actionCount < MAX_ACTIONS)
            {
                program->actions[program->actionCount++] = action;
            }
            if (action == 1)
            {
                xcb_change_property(program->connection, XCB_PROP_MODE_REPLACE, program->handle,
                                    program->atoms[atomState], XCB_ATOM_ATOM, 32, 1,
                                    &program->atoms[atomFullscreen]);
            }
            else
            {
                xcb_delete_property(program->connection, program->handle,
                                    program->atoms[atomState]);
            }
            xcb_flush(program->connection);
        }
        free(got);
    }
}

// Whether the window's place on the X server lies within a span of
// columns.
static bool PlacedWithin(const Program* program, int32_t left, int32_t right)
{
    xcb_get_geometry_reply_t* geometry = xcb_get_geometry_reply(
        program->connection, xcb_get_geometry(program->connection, program->handle), nullptr);
    bool within = geometry != nullptr && geometry->x >= left && geometry->x < right;
    free(geometry);
    return within;
}

static bool Fullscreen(const mwinContext* context, const Program* program, mwinMonitorId monitor)
{
    mwinWindowState state;
    return mwinWindow_GetState(context, program->window, &state) == mwin_success &&
           state.mode == mwin_modeBorderlessFullscreen && Same(state.monitor, monitor);
}

static void Ask(Program* program, mwinContext* context, mwinMonitorId monitor)
{
    program->outcome = -1;
    CHECK(mwinWindow_RequestFullscreen(context, program->window, monitor, &program->request) ==
              mwin_success,
          "fullscreen on a monitor asked");
}

static bool Ready(const Program* program, const mwinContext* context)
{
    switch (program->phase)
    {
    case phaseCreate:
        return program->handle != 0;
    case phaseAdded:
    {
        Program found = *program;
        return FindMonitors(&found, context);
    }
    default:
        return program->outcome >= 0;
    }
}

static void Advance(Program* program, mwinContext* context)
{
    switch (program->phase)
    {
    case phaseCreate:
        SetMonitor(program, program->width, 400, 300);
        break;
    case phaseAdded:
        (void)FindMonitors(program, context);
        Ask(program, context, program->test);
        break;
    case phaseOnTest:
        CHECK(program->outcome == mwin_outcomeDone && program->actionCount == 1 &&
                  program->actions[0] == 1,
              "the request is done, its state added once");
        CHECK(PlacedWithin(program, program->width, program->width + 400),
              "the window moves into the test's monitor first");
        CHECK(Fullscreen(context, program, program->test),
              "the window is fullscreen on the test's monitor");
        Ask(program, context, program->server);
        break;
    case phaseBack:
        CHECK(program->outcome == mwin_outcomeDone && program->actionCount == 2 &&
                  program->actions[0] == 0 && program->actions[1] == 1,
              "fullscreen on another monitor leaves the state first, then adds it");
        CHECK(PlacedWithin(program, 0, program->width), "the window moves back");
        CHECK(Fullscreen(context, program, program->server),
              "the window is fullscreen on the server's monitor");
        break;
    case phaseDone:
        break;
    }
    program->phase += 1;
    program->actionCount = 0;
    program->startNs = NowNs();
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){200.0f, 100.0f};
    program->startNs = NowNs();
    return mwinCreateWindow(context, &def, &program->window, nullptr);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        if (event.kind == mwin_eventWindowCreated)
        {
            mwinNativeHandles handles;
            program->handle =
                mwinWindow_GetNativeHandles(context, program->window, &handles) == mwin_success
                    ? (xcb_window_t)handles.handles.x11.window
                    : 0;
        }
        if (event.kind == mwin_eventRequestCompleted &&
            event.data.completion.request.index1 == program->request.index1 &&
            event.data.completion.request.generation == program->request.generation)
        {
            program->outcome = event.data.completion.outcome;
        }
    }
    Manage(program);
    if (Ready(program, context))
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

static xcb_atom_t Intern(xcb_connection_t* connection, const char* name)
{
    xcb_intern_atom_reply_t* reply = xcb_intern_atom_reply(
        connection, xcb_intern_atom(connection, 0, (uint16_t)strlen(name), name), nullptr);
    xcb_atom_t atom = reply != nullptr ? reply->atom : XCB_ATOM_NONE;
    free(reply);
    return atom;
}

// RandR 1.5, which has monitors. A server without RandR closes xcb's
// connection; one whose RandR answers no version fails the test.
static bool HasMonitors(xcb_connection_t* connection)
{
    xcb_randr_query_version_reply_t* version = xcb_randr_query_version_reply(
        connection, xcb_randr_query_version(connection, 1, 5), nullptr);
    if (version == nullptr &&
        xcb_connection_has_error(connection) != XCB_CONN_CLOSED_EXT_NOTSUPPORTED)
    {
        DisplayFail("RandR answered no version");
    }
    bool has = version != nullptr && (version->major_version > 1 ||
                                      (version->major_version == 1 && version->minor_version >= 5));
    free(version);
    return has;
}

int main(void)
{
    DisplayRequired();
    unsetenv("WAYLAND_DISPLAY");
    xcb_connection_t* connection = DisplayConnect();
    if (!HasMonitors(connection))
    {
        xcb_disconnect(connection);
        // hygiene: an X server without RandR 1.5 is a skip; CI's has it
        return 77;
    }
    static Program program;
    const xcb_screen_t* screen = xcb_setup_roots_iterator(xcb_get_setup(connection)).data;
    program = (Program){.connection = connection,
                        .root = screen->root,
                        .width = (int16_t)screen->width_in_pixels,
                        .name = Intern(connection, NAME),
                        .outcome = -1};
    static const char* const names[atomCount] = {"_NET_WM_STATE", "_NET_WM_STATE_FULLSCREEN",
                                                 "_NET_SUPPORTING_WM_CHECK"};
    for (int i = 0; i < atomCount; i++)
    {
        program.atoms[i] = Intern(connection, names[i]);
    }
    // A window manager's check window naming itself, gone with the
    // test's connection, and the messages a window manager would take.
    xcb_window_t check = xcb_generate_id(connection);
    xcb_create_window(connection, XCB_COPY_FROM_PARENT, check, program.root, -1, -1, 1, 1, 0,
                      XCB_WINDOW_CLASS_INPUT_ONLY, screen->root_visual, 0, nullptr);
    xcb_change_property(connection, XCB_PROP_MODE_REPLACE, program.root, program.atoms[atomCheck],
                        XCB_ATOM_WINDOW, 32, 1, &check);
    xcb_change_property(connection, XCB_PROP_MODE_REPLACE, check, program.atoms[atomCheck],
                        XCB_ATOM_WINDOW, 32, 1, &check);
    const uint32_t mask = XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY;
    xcb_change_window_attributes(connection, program.root, XCB_CW_EVENT_MASK, &mask);
    xcb_flush(connection);
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success, "the program runs on the X server");
    CHECK(!program.timedOut, "every phase completes in time");
    CHECK(program.phase == phaseDone, "every phase ran");
    // The test's monitor and check go, as they would trouble the next
    // test on the server. A round trip sees them done: the server may
    // take the next test's requests before a closed connection's last.
    xcb_randr_delete_monitor(connection, program.root, program.name);
    xcb_delete_property(connection, program.root, program.atoms[atomCheck]);
    free(xcb_get_input_focus_reply(connection, xcb_get_input_focus(connection), nullptr));
    xcb_disconnect(connection);
    return s_failures == 0 ? 0 : 1;
}
