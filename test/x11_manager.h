// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A window manager for the tests of X11 windows, small, on an Xvfb of the
// test's own, where no other test's windows are: it takes a window and maps
// it a step later, and hears nothing about it meanwhile, as metacity, or
// says that it took it only once it is mapped, as others may, which then
// lose a place asked for while it is fullscreen; lets
// go of a hidden window's state as EWMH asks; sizes a fullscreen one; and
// gives a window the keyboard, for which it brings a minimized one back.
// With the argument "running" a test takes the window manager that runs on
// DISPLAY for it (tools/run_x11_managers.sh). And what a window manager made
// of a window, read back by another client.

#ifndef MAUL_WINDOW_TEST_X11_MANAGER_H
#define MAUL_WINDOW_TEST_X11_MANAGER_H

#include "maul-window/native.h"
#include "maul-window/window.h"

#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <xcb/xcb.h>

#define STEP_NS 3000000000ull
// How long the X server may take to start, and to end after each time it is
// told to.
#define SERVER_NS     10000000000ull
#define SERVER_END_NS 5000000000ull
#define SCREEN_WIDTH  1280
#define SCREEN_HEIGHT 800
// Where the test's own window manager puts a window without a place, x and y.
#define OWN_PLACE 20
// How far its frames hold a window's content from their corner. It draws
// none: it only places a window as if it had one.
#define FRAME_LEFT 4
#define FRAME_TOP  24

enum
{
    stateWithdrawn = 0,
    stateNormal = 1,
    stateIconic = 3,
};

enum
{
    atomState,
    atomNetState,
    atomHidden,
    atomFullscreen,
    atomVertical,
    atomHorizontal,
    atomAbove,
    atomChange,
    atomCheck,
    atomActive,
    atomName,
    atomCount,
};

// The place and size a window had before it filled the screen, which it
// comes back to.
typedef struct Before
{
    xcb_window_t window;
    uint32_t area[4];
    // The unmappings of the window manager's own it has yet to hear of.
    int unmaps;
} Before;

// The windows whose place and size before are kept, the latest.
#define MANAGER_KEPT 8

typedef struct Manager
{
    xcb_connection_t* connection;
    xcb_window_t root;
    xcb_atom_t atoms[atomCount];
    // Whether the window manager is one that runs, not the test, and the
    // test's X server when it is.
    bool runs;
    char name[32];
    pid_t server;
    // Its check window.
    xcb_window_t check;
    // The window taken and not mapped yet, and the states it asked for.
    xcb_window_t taken;
    uint32_t asked[16];
    int askedCount;
    // The window it was last asked to give the keyboard, while it held it and
    // since, and whether it brings no minimized window back.
    xcb_window_t focused;
    bool deaf;
    // Whether it writes WM_STATE after it maps a window, not before, and
    // hears no place or size for a fullscreen window, rather than keep them.
    bool mapsFirst;
    // Whether it maps a minimized window that comes back a step after it says
    // so, and the one it is to map.
    bool mapsLater;
    xcb_window_t back;
    // It takes a window out of its frame only once it said that it let go, in
    // a turn of its own, and the one it has yet to.
    bool movesLast;
    xcb_window_t leaving;
    // As Mutter, it keeps a minimized window mapped, so that mapping one does
    // not bring it back, and shows one made maximized windowed.
    bool likeMutter;
    Before kept[MANAGER_KEPT];
    int keptNext;
} Manager;

static inline uint64_t NowNs(void)
{
    struct timespec now;
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec;
}

static inline xcb_atom_t Intern(xcb_connection_t* connection, const char* name)
{
    xcb_intern_atom_reply_t* reply = xcb_intern_atom_reply(
        connection, xcb_intern_atom(connection, 0, (uint16_t)strlen(name), name), nullptr);
    xcb_atom_t atom = reply != nullptr ? reply->atom : XCB_ATOM_NONE;
    free(reply);
    return atom;
}

// A window's 32-bit property values: how many, up to count.
static inline int Values(const Manager* manager, xcb_window_t window, xcb_atom_t property,
                         uint32_t* values, int count)
{
    xcb_get_property_reply_t* reply =
        xcb_get_property_reply(manager->connection,
                               xcb_get_property(manager->connection, 0, window, property,
                                                XCB_GET_PROPERTY_TYPE_ANY, 0, (uint32_t)count),
                               nullptr);
    int found =
        reply != nullptr && reply->format == 32 ? xcb_get_property_value_length(reply) / 4 : 0;
    if (found > 0)
    {
        memcpy(values, xcb_get_property_value(reply), (size_t)found * 4);
    }
    free(reply);
    return found;
}

// ICCCM's state of a window; one never mapped has none, as a withdrawn one.
static inline uint32_t StateOf(const Manager* manager, xcb_window_t window)
{
    uint32_t state[2] = {stateWithdrawn, 0};
    (void)Values(manager, window, manager->atoms[atomState], state, 2);
    return state[0];
}

static inline bool Has(const Manager* manager, xcb_window_t window, int atom)
{
    uint32_t states[16];
    int count = Values(manager, window, manager->atoms[atomNetState], states, 16);
    for (int i = 0; i < count; i++)
    {
        if (states[i] == manager->atoms[atom])
        {
            return true;
        }
    }
    return false;
}

// The stand-in window manager.

static inline void Put(const Manager* manager, xcb_window_t window, uint32_t state)
{
    const uint32_t values[2] = {state, XCB_WINDOW_NONE};
    xcb_change_property(manager->connection, XCB_PROP_MODE_REPLACE, window,
                        manager->atoms[atomState], manager->atoms[atomState], 32, 2, values);
}

// Adds a state to _NET_WM_STATE, or takes it away.
static inline void Change(const Manager* manager, xcb_window_t window, xcb_atom_t atom, bool add)
{
    uint32_t states[17];
    int count = Values(manager, window, manager->atoms[atomNetState], states, 16);
    int kept = 0;
    for (int i = 0; i < count; i++)
    {
        if (states[i] != atom)
        {
            states[kept++] = states[i];
        }
    }
    if (add)
    {
        states[kept++] = atom;
    }
    xcb_change_property(manager->connection, XCB_PROP_MODE_REPLACE, window,
                        manager->atoms[atomNetState], XCB_ATOM_ATOM, 32, (uint32_t)kept, states);
}

// What is kept of a window from before it filled the screen, made on first
// use.
static inline Before* KeptOf(Manager* manager, xcb_window_t window)
{
    for (int i = 0; i < MANAGER_KEPT; i++)
    {
        if (manager->kept[i].window == window)
        {
            return &manager->kept[i];
        }
    }
    Before* kept = &manager->kept[manager->keptNext++ % MANAGER_KEPT];
    *kept = (Before){.window = window};
    return kept;
}

static inline uint32_t* AreaBefore(Manager* manager, xcb_window_t window)
{
    return KeptOf(manager, window)->area;
}

// Gives a window the whole screen, or its own place and size back.
static inline void Fill(Manager* manager, xcb_window_t window, bool full)
{
    static const uint32_t whole[4] = {0, 0, SCREEN_WIDTH, SCREEN_HEIGHT};
    xcb_get_geometry_reply_t* now = xcb_get_geometry_reply(
        manager->connection, xcb_get_geometry(manager->connection, window), nullptr);
    if (full && now != nullptr)
    {
        const uint32_t own[4] = {(uint32_t)now->x, (uint32_t)now->y, now->width, now->height};
        memcpy(AreaBefore(manager, window), own, sizeof(own));
    }
    free(now);
    xcb_configure_window(manager->connection, window,
                         XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH |
                             XCB_CONFIG_WINDOW_HEIGHT,
                         full ? whole : AreaBefore(manager, window));
}

static inline bool Mapped(const Manager* manager, xcb_window_t window)
{
    xcb_get_window_attributes_reply_t* reply = xcb_get_window_attributes_reply(
        manager->connection, xcb_get_window_attributes(manager->connection, window), nullptr);
    bool mapped = reply != nullptr && reply->map_state != XCB_MAP_STATE_UNMAPPED;
    free(reply);
    return mapped;
}

static inline void Iconify(Manager* manager, xcb_window_t window)
{
    manager->focused = manager->focused == window ? 0 : manager->focused;
    if (manager->likeMutter)
    {
        xcb_map_window(manager->connection, window);
    }
    else
    {
        KeptOf(manager, window)->unmaps += Mapped(manager, window);
        xcb_unmap_window(manager->connection, window);
    }
    Put(manager, window, stateIconic);
    Change(manager, window, manager->atoms[atomHidden], true);
}

// Maps the window taken last, in the states it asked for.
static inline void MapTaken(Manager* manager)
{
    xcb_window_t window = manager->taken;
    if (window == 0)
    {
        return;
    }
    manager->taken = 0;
    xcb_change_property(manager->connection, XCB_PROP_MODE_REPLACE, window,
                        manager->atoms[atomNetState], XCB_ATOM_ATOM, 32,
                        (uint32_t)manager->askedCount, manager->asked);
    if (manager->likeMutter)
    {
        Change(manager, window, manager->atoms[atomVertical], false);
        Change(manager, window, manager->atoms[atomHorizontal], false);
    }
    if (Has(manager, window, atomFullscreen))
    {
        Fill(manager, window, true);
    }
    xcb_map_window(manager->connection, window);
    if (manager->mapsFirst)
    {
        Put(manager, window, stateNormal);
    }
}

// Maps the window that came back last.
static inline void MapBack(Manager* manager)
{
    if (manager->back != 0 && StateOf(manager, manager->back) == stateNormal)
    {
        xcb_map_window(manager->connection, manager->back);
    }
    manager->back = 0;
}

// Brings a minimized window back.
static inline void BringBack(Manager* manager, xcb_window_t window)
{
    if (!manager->deaf)
    {
        Change(manager, window, manager->atoms[atomHidden], false);
        Put(manager, window, stateNormal);
        if (manager->mapsLater)
        {
            MapBack(manager);
            manager->back = window;
            return;
        }
        xcb_map_window(manager->connection, window);
    }
}

// Whether a place asked for is the content's: otherwise it is the corner of
// the frame (ICCCM 4.1.2.3, the window's gravity).
static inline bool IsStatic(const Manager* manager, xcb_window_t window)
{
    uint32_t normal[18] = {0};
    (void)Values(manager, window, XCB_ATOM_WM_NORMAL_HINTS, normal, 18);
    return (normal[0] & (1u << 9)) != 0 && normal[17] == XCB_GRAVITY_STATIC;
}

// Moves a window by its frame: into it as it is taken, unless its place is
// the content's, and out of it as it is let go of, which metacity does to
// every window.
static inline void MoveByFrame(const Manager* manager, xcb_window_t window, int32_t times)
{
    xcb_get_geometry_reply_t* now = xcb_get_geometry_reply(
        manager->connection, xcb_get_geometry(manager->connection, window), nullptr);
    if (now != nullptr && (times < 0 || !IsStatic(manager, window)))
    {
        const uint32_t place[2] = {(uint32_t)(now->x + times * FRAME_LEFT),
                                   (uint32_t)(now->y + times * FRAME_TOP)};
        xcb_configure_window(manager->connection, window, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y,
                             place);
    }
    free(now);
}

// Tells the program that its window is in a frame now, as the X server does
// where there is one.
static inline void TellFramed(const Manager* manager, xcb_window_t window)
{
    union
    {
        xcb_reparent_notify_event_t event;
        char bytes[32];
    } framed = {0};
    framed.event.response_type = XCB_REPARENT_NOTIFY;
    framed.event.event = window;
    framed.event.window = window;
    framed.event.parent = manager->check;
    xcb_send_event(manager->connection, 0, window, XCB_EVENT_MASK_STRUCTURE_NOTIFY, framed.bytes);
}

// Takes the window that is leaving out of its frame as Mutter does, which
// moves it, and of which the X server tells the program.
static inline void LeaveFrame(Manager* manager)
{
    xcb_get_geometry_reply_t* now =
        manager->leaving == 0
            ? nullptr
            : xcb_get_geometry_reply(manager->connection,
                                     xcb_get_geometry(manager->connection, manager->leaving),
                                     nullptr);
    if (now != nullptr)
    {
        xcb_reparent_window(manager->connection, manager->leaving, manager->root,
                            (int16_t)(now->x - FRAME_LEFT), (int16_t)(now->y - FRAME_TOP));
    }
    free(now);
    manager->leaving = 0;
}

static inline void OnMapRequest(Manager* manager, xcb_window_t window)
{
    if (StateOf(manager, window) != stateWithdrawn)
    {
        BringBack(manager, window);
        return;
    }
    if (manager->movesLast)
    {
        TellFramed(manager, window);
    }
    uint32_t hints[9] = {0};
    (void)Values(manager, window, XCB_ATOM_WM_HINTS, hints, 9);
    if ((hints[0] & 2u) != 0 && hints[2] == stateIconic)
    {
        Iconify(manager, window);
        return;
    }
    uint32_t normal[1] = {0};
    (void)Values(manager, window, XCB_ATOM_WM_NORMAL_HINTS, normal, 1);
    if ((normal[0] & 1u) == 0)
    {
        // No place of the program's: one of the window manager's.
        const uint32_t place[2] = {OWN_PLACE, OWN_PLACE};
        xcb_configure_window(manager->connection, window, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y,
                             place);
    }
    else
    {
        MoveByFrame(manager, window, 1);
    }
    // Taken now and mapped later, as metacity does: meanwhile its states are
    // not those it asked for, and it is not heard.
    MapTaken(manager);
    manager->askedCount = Values(manager, window, manager->atoms[atomNetState], manager->asked, 16);
    xcb_delete_property(manager->connection, window, manager->atoms[atomNetState]);
    if (!manager->mapsFirst)
    {
        Put(manager, window, stateNormal);
    }
    manager->taken = window;
}

// A place or size as asked.
static inline void OnConfigureRequest(Manager* manager, const xcb_configure_request_event_t* asked)
{
    if (asked->window == manager->taken)
    {
        return;
    }
    bool frame =
        StateOf(manager, asked->window) != stateWithdrawn && !IsStatic(manager, asked->window);
    const uint32_t all[4] = {(uint32_t)(asked->x + (frame ? FRAME_LEFT : 0)),
                             (uint32_t)(asked->y + (frame ? FRAME_TOP : 0)), asked->width,
                             asked->height};
    static const uint16_t fields[4] = {XCB_CONFIG_WINDOW_X, XCB_CONFIG_WINDOW_Y,
                                       XCB_CONFIG_WINDOW_WIDTH, XCB_CONFIG_WINDOW_HEIGHT};
    uint32_t values[4];
    int count = 0;
    uint16_t mask = 0;
    for (int i = 0; i < 4; i++)
    {
        if ((asked->value_mask & fields[i]) != 0)
        {
            mask |= fields[i];
            values[count++] = all[i];
        }
    }
    if (StateOf(manager, asked->window) != stateWithdrawn &&
        Has(manager, asked->window, atomFullscreen))
    {
        // For when it leaves the screen again.
        uint32_t* before = AreaBefore(manager, asked->window);
        for (int i = 0; i < 4 && !manager->mapsFirst; i++)
        {
            before[i] = (mask & fields[i]) != 0 ? all[i] : before[i];
        }
        return;
    }
    xcb_configure_window(manager->connection, asked->window, mask, values);
}

static inline void OnMessage(Manager* manager, const xcb_client_message_event_t* message)
{
    if (message->window == manager->taken || StateOf(manager, message->window) == stateWithdrawn)
    {
        // No window of the window manager's, or not yet.
        return;
    }
    if (message->type == manager->atoms[atomChange] && message->data.data32[0] == stateIconic)
    {
        Iconify(manager, message->window);
    }
    if (message->type == manager->atoms[atomActive])
    {
        manager->focused = message->window;
        if (StateOf(manager, message->window) == stateIconic)
        {
            BringBack(manager, message->window);
        }
    }
    if (message->type == manager->atoms[atomNetState])
    {
        bool full = Has(manager, message->window, atomFullscreen);
        for (int i = 1; i <= 2; i++)
        {
            if (message->data.data32[i] != 0)
            {
                Change(manager, message->window, message->data.data32[i],
                       message->data.data32[0] == 1);
            }
        }
        if (full != Has(manager, message->window, atomFullscreen))
        {
            Fill(manager, message->window, !full);
        }
    }
}

// Does what a window manager does with what has arrived, up to a number of
// things: how many it did.
static inline int ManageSome(Manager* manager, int most)
{
    if (most == 0)
    {
        return 0;
    }
    int count = (manager->taken != 0) + (manager->back != 0) + (manager->leaving != 0);
    LeaveFrame(manager);
    MapTaken(manager);
    MapBack(manager);
    xcb_generic_event_t* got = nullptr;
    while (count < most && (got = xcb_poll_for_event(manager->connection)) != nullptr)
    {
        const xcb_unmap_notify_event_t* unmap = (const xcb_unmap_notify_event_t*)got;
        bool sent = (got->response_type & 0x80) != 0;
        switch (got->response_type & 0x7F)
        {
        case XCB_MAP_REQUEST:
            OnMapRequest(manager, ((const xcb_map_request_event_t*)got)->window);
            break;
        case XCB_CONFIGURE_REQUEST:
            OnConfigureRequest(manager, (const xcb_configure_request_event_t*)got);
            break;
        case XCB_CLIENT_MESSAGE:
            OnMessage(manager, (const xcb_client_message_event_t*)got);
            break;
        case XCB_UNMAP_NOTIFY:
            if (!sent && KeptOf(manager, unmap->window)->unmaps > 0)
            {
                KeptOf(manager, unmap->window)->unmaps -= 1;
                break;
            }
            // The program's, by itself or told: the window is withdrawn. Of a
            // window it let go of already, the second of the two is nothing.
            if ((manager->taken == unmap->window ||
                 StateOf(manager, unmap->window) != stateWithdrawn) &&
                (sent || StateOf(manager, unmap->window) == stateNormal))
            {
                // It may have mapped it again before it heard.
                KeptOf(manager, unmap->window)->unmaps += Mapped(manager, unmap->window);
                xcb_unmap_window(manager->connection, unmap->window);
                if (!manager->movesLast)
                {
                    MoveByFrame(manager, unmap->window, -1);
                }
                manager->taken = manager->taken == unmap->window ? 0 : manager->taken;
                manager->focused = manager->focused == unmap->window ? 0 : manager->focused;
                xcb_delete_property(manager->connection, unmap->window,
                                    manager->atoms[atomNetState]);
                xcb_delete_property(manager->connection, unmap->window, manager->atoms[atomState]);
                if (manager->movesLast)
                {
                    LeaveFrame(manager);
                    manager->leaving = unmap->window;
                }
            }
            break;
        default:
            break;
        }
        free(got);
        count += 1;
    }
    xcb_flush(manager->connection);
    return count;
}

// Does all of it.
static inline int Manage(Manager* manager)
{
    return ManageSome(manager, INT_MAX);
}

static inline void BecomeManager(Manager* manager, const xcb_screen_t* screen)
{
    xcb_window_t check = xcb_generate_id(manager->connection);
    xcb_create_window(manager->connection, XCB_COPY_FROM_PARENT, check, manager->root, -1, -1, 1, 1,
                      0, XCB_WINDOW_CLASS_INPUT_ONLY, screen->root_visual, 0, nullptr);
    manager->check = check;
    const xcb_window_t named[2] = {manager->root, check};
    for (int i = 0; i < 2; i++)
    {
        xcb_change_property(manager->connection, XCB_PROP_MODE_REPLACE, named[i],
                            manager->atoms[atomCheck], XCB_ATOM_WINDOW, 32, 1, &check);
    }
    // It says that it puts windows into frames.
    const xcb_atom_t supported[1] = {Intern(manager->connection, "_NET_FRAME_EXTENTS")};
    xcb_change_property(manager->connection, XCB_PROP_MODE_REPLACE, manager->root,
                        Intern(manager->connection, "_NET_SUPPORTED"), XCB_ATOM_ATOM, 32, 1,
                        supported);
    const uint32_t mask = XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY;
    xcb_change_window_attributes(manager->connection, manager->root, XCB_CW_EVENT_MASK, &mask);
    xcb_flush(manager->connection);
}

// Reads the name of the window manager that runs from its check window.
static inline void ReadName(Manager* manager)
{
    uint32_t check[1] = {0};
    (void)Values(manager, manager->root, manager->atoms[atomCheck], check, 1);
    xcb_get_property_reply_t* reply = xcb_get_property_reply(
        manager->connection,
        xcb_get_property(manager->connection, 0, check[0], manager->atoms[atomName],
                         XCB_GET_PROPERTY_TYPE_ANY, 0, sizeof(manager->name) / 4),
        nullptr);
    int length = reply != nullptr ? xcb_get_property_value_length(reply) : 0;
    length = length < (int)sizeof(manager->name) ? length : (int)sizeof(manager->name) - 1;
    if (length > 0)
    {
        memcpy(manager->name, xcb_get_property_value(reply), (size_t)length);
    }
    free(reply);
}

// Whether it is a window manager that runs, by the start of its name.
static inline bool IsManager(const Manager* manager, const char* name)
{
    return manager->runs && strncmp(manager->name, name, strlen(name)) == 0;
}

// Waits for the window manager that runs: until it has taken some windows of
// the test's for two seconds on end, each at once, since one that is starting
// names itself before it hears of windows, and then may stop for a while. False
// when none does, as one that did not start.
static inline bool ManagerRuns(const Manager* manager, const xcb_screen_t* screen)
{
    uint64_t startNs = NowNs();
    uint64_t quickNs = startNs;
    while (NowNs() - quickNs < 2000000000ull && NowNs() - startNs < 5 * STEP_NS)
    {
        bool taken = false;
        xcb_window_t window = xcb_generate_id(manager->connection);
        xcb_create_window(manager->connection, XCB_COPY_FROM_PARENT, window, manager->root, 0, 0,
                          50, 50, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, screen->root_visual, 0,
                          nullptr);
        xcb_map_window(manager->connection, window);
        uint64_t mappedNs = NowNs();
        while (!taken && NowNs() - mappedNs < STEP_NS / 10)
        {
            struct timespec pause = {0, 10000000};
            // hygiene: yields while the window manager starts, within the deadline
            (void)nanosleep(&pause, nullptr);
            taken = StateOf(manager, window) == stateNormal;
        }
        quickNs = taken && NowNs() - mappedNs < 100000000ull ? quickNs : NowNs();
        xcb_destroy_window(manager->connection, window);
        xcb_flush(manager->connection);
    }
    return NowNs() - quickNs >= 2000000000ull;
}

// Reads from an X server that starts, within its time.
static inline ssize_t ReadServer(pid_t server, uint64_t startNs, int end, char* into, size_t size)
{
    uint64_t now = NowNs();
    uint64_t leftNs = now - startNs < SERVER_NS ? SERVER_NS - (now - startNs) : 0;
    struct pollfd watch = {.fd = end, .events = POLLIN};
    if (poll(&watch, 1, (int)(leftNs / 1000000ull)) == 0)
    {
        (void)printf("FAIL: Xvfb did not name its display within %llu s\n",
                     SERVER_NS / 1000000000ull);
        (void)fflush(stdout);
        (void)kill(server, SIGKILL);
        (void)waitpid(server, nullptr, 0);
        _exit(1);
    }
    return read(end, into, size);
}

// Starts an X server on a display of its own choice and names it in
// DISPLAY: its process, or 0 where there is none.
static inline pid_t StartServer(void)
{
    int ends[2];
    if (pipe(ends) != 0)
    {
        return 0;
    }
    pid_t server = fork();
    if (server == 0)
    {
        char number[16];
        (void)snprintf(number, sizeof(number), "%d", ends[1]);
        (void)close(ends[0]);
        // Its keymap compiler's warnings are nobody's here.
        (void)!freopen("/dev/null", "w", stderr);
        execlp("Xvfb", "Xvfb", "-displayfd", number, "-screen", "0", "1280x800x24", "-nolisten",
               "tcp", (char*)nullptr);
        _exit(127);
    }
    (void)close(ends[1]);
    char display[16] = ":";
    // It writes its number and a newline once it takes connections.
    size_t length = 1;
    ssize_t got = 0;
    uint64_t startNs = NowNs();
    while (length < sizeof(display) - 1 &&
           (got = ReadServer(server, startNs, ends[0], display + length,
                             sizeof(display) - 1 - length)) > 0 &&
           memchr(display, '\n', length + (size_t)got) == nullptr)
    {
        length += (size_t)got;
    }
    (void)close(ends[0]);
    display[strcspn(display, "\n")] = '\0';
    if (got <= 0)
    {
        (void)waitpid(server, nullptr, 0);
        return 0;
    }
    (void)setenv("DISPLAY", display, 1);
    return server;
}

static inline xcb_window_t Handle(mwinContext* context, mwinWindowId window)
{
    mwinNativeHandles handles;
    return mwinWindow_GetNativeHandles(context, window, &handles) == mwin_success
               ? (xcb_window_t)handles.handles.x11.window
               : 0;
}

// Whether the window manager gave a window a mode.
static inline bool Given(const Manager* manager, xcb_window_t window, mwinWindowMode mode)
{
    if (mode == mwin_modeMinimized)
    {
        return StateOf(manager, window) == stateIconic && Has(manager, window, atomHidden);
    }
    bool maximized = Has(manager, window, atomVertical) && Has(manager, window, atomHorizontal);
    return StateOf(manager, window) == stateNormal && !Has(manager, window, atomHidden) &&
           Has(manager, window, atomFullscreen) == (mode == mwin_modeBorderlessFullscreen) &&
           // Some keep a fullscreen window maximized below it.
           (maximized == (mode == mwin_modeMaximized) || mode == mwin_modeBorderlessFullscreen);
}

// Whether a window has its own place, unless none is given, and size: what the test's own window
// manager keeps beneath fullscreen.
static inline bool HasOwn(Manager* manager, xcb_window_t window, const uint32_t* place,
                          const uint32_t* size)
{
    xcb_get_geometry_reply_t* now = xcb_get_geometry_reply(
        manager->connection, xcb_get_geometry(manager->connection, window), nullptr);
    uint32_t own[4] = {0};
    if (now != nullptr)
    {
        const uint32_t geometry[4] = {(uint32_t)now->x, (uint32_t)now->y, now->width, now->height};
        memcpy(own, geometry, sizeof(own));
    }
    free(now);
    if (Has(manager, window, atomFullscreen))
    {
        memcpy(own, AreaBefore(manager, window), sizeof(own));
    }
    return (place == nullptr || memcmp(own, place, 8) == 0) &&
           (size == nullptr || memcmp(own + 2, size, 8) == 0);
}

// Starts a window manager of the test's own on an X server of its own, or
// with the argument "running" waits for the one that runs on DISPLAY. Exits
// skipped (77) without Xvfb, and failing without a window manager.
static inline void ManagerStart(Manager* manager, int argc, char** argv)
{
    for (int i = 1; i < argc; i++)
    {
        manager->runs = manager->runs || strcmp(argv[i], "running") == 0;
    }
    manager->server = manager->runs ? 0 : StartServer();
    if (!manager->runs && manager->server == 0)
    {
        // hygiene: no Xvfb here is a skip, and CI requires one
        exit(77);
    }
    manager->connection = xcb_connect(nullptr, nullptr);
    if (xcb_connection_has_error(manager->connection) != 0)
    {
        (void)printf("FAIL: no connection to the X server on %s\n", getenv("DISPLAY"));
        exit(1);
    }
    static const char* const names[atomCount] = {"WM_STATE",
                                                 "_NET_WM_STATE",
                                                 "_NET_WM_STATE_HIDDEN",
                                                 "_NET_WM_STATE_FULLSCREEN",
                                                 "_NET_WM_STATE_MAXIMIZED_VERT",
                                                 "_NET_WM_STATE_MAXIMIZED_HORZ",
                                                 "_NET_WM_STATE_ABOVE",
                                                 "WM_CHANGE_STATE",
                                                 "_NET_SUPPORTING_WM_CHECK",
                                                 "_NET_ACTIVE_WINDOW",
                                                 "_NET_WM_NAME"};
    for (int i = 0; i < atomCount; i++)
    {
        manager->atoms[i] = Intern(manager->connection, names[i]);
    }
    const xcb_screen_t* screen = xcb_setup_roots_iterator(xcb_get_setup(manager->connection)).data;
    manager->root = screen->root;
    if (!manager->runs)
    {
        BecomeManager(manager, screen);
    }
    else if (!ManagerRuns(manager, screen))
    {
        (void)printf("FAIL: no window manager runs\n");
        exit(1);
    }
    if (manager->runs)
    {
        ReadName(manager);
        (void)printf("the window manager is %s\n", manager->name);
    }
    (void)unsetenv("WAYLAND_DISPLAY");
}

// Tells an X server to end: whether it did within its time.
static inline bool ServerEnds(pid_t server)
{
    (void)kill(server, SIGTERM);
    uint64_t sentNs = NowNs();
    while (waitpid(server, nullptr, WNOHANG) == 0)
    {
        if (NowNs() - sentNs > SERVER_END_NS)
        {
            return false;
        }
        struct timespec pause = {0, 500000};
        // hygiene: yields while the X server ends, within the deadline
        (void)nanosleep(&pause, nullptr);
    }
    return true;
}

static inline void ManagerStop(Manager* manager)
{
    xcb_disconnect(manager->connection);
    if (manager->server == 0 || ServerEnds(manager->server))
    {
        return;
    }
    // An X server resets once its last client left, and loses a SIGTERM that
    // comes at the moment it clears its flag for that.
    (void)printf("Xvfb did not end after SIGTERM within %llu s: told again\n",
                 SERVER_END_NS / 1000000000ull);
    if (!ServerEnds(manager->server))
    {
        (void)printf("Xvfb did not end after a second SIGTERM either: killed\n");
        (void)kill(manager->server, SIGKILL);
        (void)waitpid(manager->server, nullptr, 0);
    }
}

#endif // MAUL_WINDOW_TEST_X11_MANAGER_H
