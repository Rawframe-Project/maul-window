// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Monitor hotplug on the X11 backend, a RandR monitor set and deleted on
// the X server by the test's own connection as a desktop's settings
// would: one set while the program runs arrives as a monitor with its
// name, place and physical size, one monitor the primary; deleted and set
// again with another size at once, it changes, as it does moved alone
// and with another physical width alone; another monitor set leaves it
// unchanged. Set apart from the screen, a window whose center moves onto
// it is on it, one whose center is on the screen's left edge back on the
// server's monitor, and one whose center is just past the screen's
// bottom on neither, staying where it was. Deleted, it is removed and
// its id goes stale, while the server's own monitor stays. Skipped (exit status 77) without DISPLAY
// or RandR 1.5.

#include "test_harness.h"
#include "x11_display.h"

#include "maul-window/event.h"
#include "maul-window/monitor.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/uio.h>
#include <time.h>
#include <xcb/randr.h>
#include <xcb/xcb.h>
#include <xcb/xcbext.h>

#define DEADLINE_NS 5000000000ull
#define MAX_RECORDS 64
#define NAME        "MAUL-TEST-1"
#define OTHER       "MAUL-TEST-2"

typedef enum Phase
{
    phaseCreate,
    phaseAdded,
    phaseChanged,
    phaseMoved,
    phaseMeasured,
    phaseOther,
    phaseApart,
    phaseOnIt,
    phaseEdge,
    phaseBack,
    phaseBottom,
    phaseRemoved,
    phaseDone,
} Phase;

typedef struct Program
{
    xcb_connection_t* connection;
    xcb_window_t root;
    xcb_atom_t name;
    xcb_atom_t other;
    // The size of the X server's screen.
    int16_t width;
    int16_t height;
    size_t before;
    Phase phase;
    uint64_t startNs;
    mwinWindowId window;
    mwinMonitorId monitor;
    mwinEvent records[MAX_RECORDS];
    int count;
    bool timedOut;
} Program;

static uint64_t NowNs(void)
{
    struct timespec now;
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec;
}

// Sets a monitor of the test's, not tied to any output, as xrandr
// --setmonitor does. The request is built here: libxcb-randr 1.15's
// xcb_randr_set_monitor closes the connection with a length error.
static void SetNamed(Program* program, xcb_atom_t name, int16_t x, uint16_t width, uint16_t height,
                     uint16_t widthMm)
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
        .name = name,
        .x = x,
        .y = 0,
        .width = width,
        .height = height,
        .width_in_millimeters = widthMm,
        .height_in_millimeters = 60,
    };
    struct iovec parts[4] = {
        [2] = {&head, sizeof(head)},
        [3] = {&info, sizeof(info)},
    };
    (void)xcb_send_request(program->connection, 0, parts + 2, &request);
    xcb_flush(program->connection);
}

static void SetMonitor(Program* program, int16_t x, uint16_t width, uint16_t height)
{
    SetNamed(program, program->name, x, width, height, 100);
}

// The X server refuses a name it has: a desktop redefines a monitor by
// deleting and setting it, here under a grab so that the backend reads
// only the result.
static void Redefine(Program* program, int16_t x, uint16_t widthMm)
{
    xcb_grab_server(program->connection);
    xcb_randr_delete_monitor(program->connection, program->root, program->name);
    SetNamed(program, program->name, x, 400, 300, widthMm);
    xcb_ungrab_server(program->connection);
    xcb_flush(program->connection);
}

static const mwinEvent* Find(const Program* program, mwinEventKind type)
{
    for (int i = 0; i < program->count; i++)
    {
        if (program->records[i].kind == type)
        {
            return &program->records[i];
        }
    }
    return nullptr;
}

// The monitor of a name among the connected ones, or false.
static bool Named(const mwinContext* context, mwinMonitorId* found, mwinMonitorInfo* info)
{
    mwinMonitorId monitors[8];
    size_t count = 0;
    if (mwinContext_GetMonitors(context, monitors, 8, &count) != mwin_success)
    {
        return false;
    }
    for (size_t i = 0; i < count; i++)
    {
        if (mwinMonitor_GetInfo(context, monitors[i], info) == mwin_success &&
            info->nameLength == strlen(NAME) && memcmp(info->name, NAME, strlen(NAME)) == 0)
        {
            *found = monitors[i];
            return true;
        }
    }
    return false;
}

static size_t Monitors(const mwinContext* context)
{
    mwinMonitorId monitors[8];
    size_t count = 99;
    return mwinContext_GetMonitors(context, monitors, 8, &count) == mwin_success ? count : 99;
}

// The connected monitors that are the primary one.
static int Primaries(const mwinContext* context)
{
    mwinMonitorId monitors[8];
    size_t count = 0;
    int primaries = 0;
    if (mwinContext_GetMonitors(context, monitors, 8, &count) == mwin_success)
    {
        for (size_t i = 0; i < count; i++)
        {
            mwinMonitorInfo info;
            primaries +=
                mwinMonitor_GetInfo(context, monitors[i], &info) == mwin_success && info.primary;
        }
    }
    return primaries;
}

static bool Same(mwinMonitorId a, mwinMonitorId b)
{
    return memcmp(&a, &b, sizeof(a)) == 0;
}

// Whether a record of a type came for the test's monitor.
static bool Came(const Program* program, mwinEventKind type)
{
    for (int i = 0; i < program->count; i++)
    {
        if (program->records[i].kind == type &&
            (type == mwin_eventMonitorAdded ||
             Same(program->records[i].data.monitor, program->monitor)))
        {
            return true;
        }
    }
    return false;
}

// Whether the window was reported on the test's monitor, or on another.
static bool Shown(const Program* program, bool onTest)
{
    for (int i = 0; i < program->count; i++)
    {
        if (program->records[i].kind == mwin_eventDisplayChanged &&
            Same(program->records[i].data.monitor, program->monitor) == onTest)
        {
            return true;
        }
    }
    return false;
}

static void Place(const Program* program, mwinContext* context, float x, float y)
{
    CHECK(mwinWindow_RequestPosition(context, program->window, (mwinPosition){x, y}, nullptr) ==
              mwin_success,
          "a place");
}

static bool Ready(const Program* program)
{
    switch (program->phase)
    {
    case phaseCreate:
        return Find(program, mwin_eventWindowCreated) != nullptr;
    case phaseAdded:
        return Came(program, mwin_eventMonitorAdded);
    case phaseChanged:
    case phaseMoved:
    case phaseMeasured:
        return Came(program, mwin_eventMonitorChanged);
    case phaseOther:
        return Came(program, mwin_eventMonitorAdded);
    case phaseApart:
        return Came(program, mwin_eventMonitorChanged);
    case phaseOnIt:
    case phaseBack:
        return Shown(program, true);
    case phaseEdge:
        return Shown(program, false);
    case phaseBottom:
        return Find(program, mwin_eventMoved) != nullptr;
    case phaseRemoved:
        return Came(program, mwin_eventMonitorRemoved);
    default:
        return false;
    }
}

static void Advance(Program* program, mwinContext* context)
{
    mwinMonitorInfo info;
    switch (program->phase)
    {
    case phaseCreate:
        program->before = Monitors(context);
        CHECK(program->before >= 1 && !Named(context, &program->monitor, &info),
              "the server's own monitor, and not the test's");
        SetMonitor(program, 640, 320, 200);
        break;
    case phaseAdded:
        CHECK(Named(context, &program->monitor, &info) &&
                  Monitors(context) == program->before + 1 && info.bounds.x == 640 &&
                  info.bounds.y == 0 && info.bounds.width == 320 && info.bounds.height == 200 &&
                  info.widthMm == 100 && info.heightMm == 60 && Primaries(context) == 1,
              "a monitor set arrives with its name, place and size, one monitor the primary");
        Redefine(program, 640, 100);
        break;
    case phaseChanged:
        CHECK(mwinMonitor_GetInfo(context, program->monitor, &info) == mwin_success &&
                  info.bounds.width == 400 && info.bounds.height == 300,
              "set again, the same monitor changes");
        Redefine(program, 700, 100);
        break;
    case phaseMoved:
        CHECK(mwinMonitor_GetInfo(context, program->monitor, &info) == mwin_success &&
                  info.bounds.x == 700 && info.bounds.width == 400,
              "moved alone, it changes");
        Redefine(program, 700, 120);
        break;
    case phaseMeasured:
        CHECK(mwinMonitor_GetInfo(context, program->monitor, &info) == mwin_success &&
                  info.widthMm == 120 && info.bounds.x == 700,
              "with another physical width alone, it changes");
        SetNamed(program, program->other, 0, 200, 100, 50);
        break;
    case phaseOther:
        CHECK(!Came(program, mwin_eventMonitorChanged), "another monitor set leaves it unchanged");
        xcb_randr_delete_monitor(program->connection, program->root, program->other);
        Redefine(program, program->width, 120);
        break;
    case phaseApart:
        // The window is 200 by 100: its center is 100 and 50 in.
        Place(program, context, (float)program->width + 100.0f, 50.0f);
        break;
    case phaseOnIt:
        Place(program, context, -100.0f, 100.0f);
        break;
    case phaseEdge:
        Place(program, context, (float)program->width + 100.0f, 50.0f);
        break;
    case phaseBack:
        Place(program, context, (float)program->width / 2.0f, (float)program->height - 50.0f);
        break;
    case phaseBottom:
        CHECK(Find(program, mwin_eventDisplayChanged) == nullptr,
              "a center past the screen's bottom on neither");
        xcb_randr_delete_monitor(program->connection, program->root, program->name);
        xcb_flush(program->connection);
        break;
    default:
        CHECK(Monitors(context) == program->before &&
                  mwinMonitor_GetInfo(context, program->monitor, &info) == mwin_errorStale,
              "deleted, it is removed and its id goes stale; the server's stays");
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
    def.size = (mwinSize){200.0f, 100.0f};
    program->startNs = NowNs();
    return mwinCreateWindow(context, &def, &program->window, nullptr);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success && program->count < MAX_RECORDS)
    {
        program->records[program->count++] = event;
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
    // An X server without RandR 1.5's monitors cannot run the test.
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
                        .height = (int16_t)screen->height_in_pixels,
                        .name = Intern(connection, NAME),
                        .other = Intern(connection, OTHER)};
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success, "the program runs on the X server");
    CHECK(!program.timedOut, "every phase completes in time");
    CHECK(program.phase == phaseDone, "every phase ran");
    // A monitor a failed run left behind would trouble the next. A round
    // trip sees them gone: the server may take the next test's requests
    // before a closed connection's last.
    xcb_randr_delete_monitor(connection, program.root, program.name);
    xcb_randr_delete_monitor(connection, program.root, program.other);
    free(xcb_get_input_focus_reply(connection, xcb_get_input_focus(connection), nullptr));
    xcb_disconnect(connection);
    return s_failures == 0 ? 0 : 1;
}
