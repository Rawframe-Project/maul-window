// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The X11 backend's windows made in a mode, or asked for one while they
// are hidden, read back from what the window manager made of them
// (WM_STATE, _NET_WM_STATE) and from the program's own state:
// - a hidden window has the mode of its def, or the one asked for since,
//   and stays hidden;
// - a place asked for while it is hidden is where it shows, and shows
//   again;
// - shown, the window manager gives it that mode, and again once it was
//   hidden and shown, minimized or not, always on top as before;
// - asked to be windowed it is, a minimized one included.
// - the same for what is asked in the frame that makes the window, and for
//   one hidden and shown in one frame, which the window manager has not
//   let go of when it is to show again;
// - one that does not resize is bounded to its size again after it was
//   fullscreen.
// The window manager is a small one of the test's own, on an Xvfb of its
// own, where no other test's windows are: it lets go of a hidden window's
// state as EWMH asks, and sizes a fullscreen one. With the argument
// "running" it is the one that runs on DISPLAY (the nightly job).
// Skipped (exit status 77) without Xvfb.

#include "test_harness.h"

#include "maul-window/event.h"
#include "maul-window/native.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <xcb/xcb.h>

#define STEP_NS       3000000000ull
#define SCREEN_WIDTH  1280
#define SCREEN_HEIGHT 800
#define WIDTH         320
#define HEIGHT        200
// Where a window is placed, and how far a frame may move its client area.
#define PLACE_X 400.0f
#define PLACE_Y 300.0f
#define FRAME   60.0f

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
    atomCount,
};

// A window: its def's mode and whether it is made visible, the mode asked
// for while it is hidden (-1 for none), and the one it is to show in.
typedef struct Case
{
    mwinWindowMode mode;
    bool visible;
    int asked;
    mwinWindowMode shown;
    const char* what;
    // Placed at PLACE while it is hidden.
    bool placed;
    // Asked for the mode, or to be hidden, in the frame that makes it.
    bool atOnce;
    // Does not resize.
    bool fixed;
} Case;

static const Case s_cases[] = {
    {.mode = mwin_modeWindowed, .asked = -1, .shown = mwin_modeWindowed, .what = "made hidden"},
    {.mode = mwin_modeWindowed,
     .asked = -1,
     .shown = mwin_modeWindowed,
     .what = "placed while hidden",
     .placed = true},
    {.mode = mwin_modeMaximized,
     .asked = -1,
     .shown = mwin_modeMaximized,
     .what = "made hidden and maximized"},
    {.mode = mwin_modeMinimized,
     .asked = -1,
     .shown = mwin_modeMinimized,
     .what = "made hidden and minimized"},
    {.mode = mwin_modeBorderlessFullscreen,
     .asked = -1,
     .shown = mwin_modeBorderlessFullscreen,
     .what = "made hidden and fullscreen"},
    {.mode = mwin_modeWindowed,
     .asked = mwin_modeMaximized,
     .shown = mwin_modeMaximized,
     .what = "maximized while hidden"},
    {.mode = mwin_modeMaximized,
     .asked = mwin_modeMinimized,
     .shown = mwin_modeMinimized,
     .what = "minimized while hidden"},
    {.mode = mwin_modeMinimized,
     .asked = mwin_modeWindowed,
     .shown = mwin_modeWindowed,
     .what = "windowed while hidden"},
    {.mode = mwin_modeMaximized,
     .asked = -1,
     .shown = mwin_modeMaximized,
     .what = "made maximized",
     .visible = true},
    {.mode = mwin_modeMinimized,
     .asked = -1,
     .shown = mwin_modeMinimized,
     .what = "made minimized",
     .visible = true},
    {.mode = mwin_modeMaximized,
     .asked = mwin_modeWindowed,
     .shown = mwin_modeWindowed,
     .what = "made maximized, windowed at once",
     .visible = true,
     .atOnce = true},
    {.mode = mwin_modeWindowed,
     .asked = mwin_modeMaximized,
     .shown = mwin_modeMaximized,
     .what = "made windowed, maximized at once",
     .visible = true,
     .atOnce = true},
    {.mode = mwin_modeMaximized,
     .asked = -1,
     .shown = mwin_modeMaximized,
     .what = "made maximized, hidden at once",
     .visible = true,
     .atOnce = true},
    {.mode = mwin_modeWindowed,
     .asked = -1,
     .shown = mwin_modeWindowed,
     .what = "does not resize",
     .visible = true,
     .fixed = true},
};
#define CASE_COUNT (sizeof(s_cases) / sizeof(s_cases[0]))

typedef enum Phase
{
    phaseMade,
    phaseAsked,
    phaseShown,
    phaseHidden,
    phaseShownAgain,
    phaseBlinked,
    phaseFullscreen,
    phaseWindowed,
} Phase;

typedef struct Program
{
    xcb_connection_t* connection;
    xcb_window_t root;
    xcb_atom_t atoms[atomCount];
    // Whether the test is the window manager.
    bool manages;
    size_t at;
    Phase phase;
    uint64_t startNs;
    mwinWindowId window;
    mwinRequestId request;
    // The outcome of the request, -1 before it, and how often the window was
    // told to be hidden since the phase began.
    int outcome;
    int hides;
    // A fullscreen window's place and size before, by the window manager.
    uint32_t before[4];
} Program;

static uint64_t NowNs(void)
{
    struct timespec now;
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec;
}

static xcb_atom_t Intern(xcb_connection_t* connection, const char* name)
{
    xcb_intern_atom_reply_t* reply = xcb_intern_atom_reply(
        connection, xcb_intern_atom(connection, 0, (uint16_t)strlen(name), name), nullptr);
    xcb_atom_t atom = reply != nullptr ? reply->atom : XCB_ATOM_NONE;
    free(reply);
    return atom;
}

// A window's 32-bit property values: how many, up to count.
static int Values(const Program* program, xcb_window_t window, xcb_atom_t property,
                  uint32_t* values, int count)
{
    xcb_get_property_reply_t* reply =
        xcb_get_property_reply(program->connection,
                               xcb_get_property(program->connection, 0, window, property,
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
static uint32_t StateOf(const Program* program, xcb_window_t window)
{
    uint32_t state[2] = {stateWithdrawn, 0};
    (void)Values(program, window, program->atoms[atomState], state, 2);
    return state[0];
}

static bool Has(const Program* program, xcb_window_t window, int atom)
{
    uint32_t states[16];
    int count = Values(program, window, program->atoms[atomNetState], states, 16);
    for (int i = 0; i < count; i++)
    {
        if (states[i] == program->atoms[atom])
        {
            return true;
        }
    }
    return false;
}

// The stand-in window manager.

static void Put(const Program* program, xcb_window_t window, uint32_t state)
{
    const uint32_t values[2] = {state, XCB_WINDOW_NONE};
    xcb_change_property(program->connection, XCB_PROP_MODE_REPLACE, window,
                        program->atoms[atomState], program->atoms[atomState], 32, 2, values);
}

// Adds a state to _NET_WM_STATE, or takes it away.
static void Change(const Program* program, xcb_window_t window, xcb_atom_t atom, bool add)
{
    uint32_t states[17];
    int count = Values(program, window, program->atoms[atomNetState], states, 16);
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
    xcb_change_property(program->connection, XCB_PROP_MODE_REPLACE, window,
                        program->atoms[atomNetState], XCB_ATOM_ATOM, 32, (uint32_t)kept, states);
}

// Gives a window the whole screen, or its own place and size back.
static void Fill(Program* program, xcb_window_t window, bool full)
{
    static const uint32_t whole[4] = {0, 0, SCREEN_WIDTH, SCREEN_HEIGHT};
    xcb_get_geometry_reply_t* now = xcb_get_geometry_reply(
        program->connection, xcb_get_geometry(program->connection, window), nullptr);
    if (full && now != nullptr)
    {
        const uint32_t own[4] = {(uint32_t)now->x, (uint32_t)now->y, now->width, now->height};
        memcpy(program->before, own, sizeof(own));
    }
    free(now);
    xcb_configure_window(program->connection, window,
                         XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH |
                             XCB_CONFIG_WINDOW_HEIGHT,
                         full ? whole : program->before);
}

static void Iconify(const Program* program, xcb_window_t window)
{
    xcb_unmap_window(program->connection, window);
    Put(program, window, stateIconic);
    Change(program, window, program->atoms[atomHidden], true);
}

static void OnMapRequest(Program* program, xcb_window_t window)
{
    uint32_t hints[9] = {0};
    (void)Values(program, window, XCB_ATOM_WM_HINTS, hints, 9);
    if (StateOf(program, window) == stateWithdrawn && (hints[0] & 2u) != 0 &&
        hints[2] == stateIconic)
    {
        Iconify(program, window);
        return;
    }
    uint32_t normal[1] = {0};
    (void)Values(program, window, XCB_ATOM_WM_NORMAL_HINTS, normal, 1);
    if (StateOf(program, window) == stateWithdrawn && (normal[0] & 1u) == 0)
    {
        // No place of the program's: one of the window manager's.
        const uint32_t place[2] = {20, 20};
        xcb_configure_window(program->connection, window, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y,
                             place);
    }
    Change(program, window, program->atoms[atomHidden], false);
    if (StateOf(program, window) == stateWithdrawn && Has(program, window, atomFullscreen))
    {
        Fill(program, window, true);
    }
    Put(program, window, stateNormal);
    xcb_map_window(program->connection, window);
}

// A place or size as asked.
static void OnConfigureRequest(const Program* program, const xcb_configure_request_event_t* asked)
{
    const uint32_t all[4] = {(uint32_t)(int32_t)asked->x, (uint32_t)(int32_t)asked->y, asked->width,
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
    xcb_configure_window(program->connection, asked->window, mask, values);
}

static void OnMessage(Program* program, const xcb_client_message_event_t* message)
{
    if (StateOf(program, message->window) == stateWithdrawn)
    {
        // No window of the window manager's.
        return;
    }
    if (message->type == program->atoms[atomChange] && message->data.data32[0] == stateIconic)
    {
        Iconify(program, message->window);
    }
    if (message->type == program->atoms[atomNetState])
    {
        bool full = Has(program, message->window, atomFullscreen);
        for (int i = 1; i <= 2; i++)
        {
            if (message->data.data32[i] != 0)
            {
                Change(program, message->window, message->data.data32[i],
                       message->data.data32[0] == 1);
            }
        }
        if (full != Has(program, message->window, atomFullscreen))
        {
            Fill(program, message->window, !full);
        }
    }
}

static void Manage(Program* program)
{
    xcb_generic_event_t* got = nullptr;
    while ((got = xcb_poll_for_event(program->connection)) != nullptr)
    {
        const xcb_unmap_notify_event_t* unmap = (const xcb_unmap_notify_event_t*)got;
        bool sent = (got->response_type & 0x80) != 0;
        switch (got->response_type & 0x7F)
        {
        case XCB_MAP_REQUEST:
            OnMapRequest(program, ((const xcb_map_request_event_t*)got)->window);
            break;
        case XCB_CONFIGURE_REQUEST:
            OnConfigureRequest(program, (const xcb_configure_request_event_t*)got);
            break;
        case XCB_CLIENT_MESSAGE:
            OnMessage(program, (const xcb_client_message_event_t*)got);
            break;
        case XCB_UNMAP_NOTIFY:
            // The program's, by itself or told: the window is withdrawn.
            if (sent || StateOf(program, unmap->window) == stateNormal)
            {
                xcb_delete_property(program->connection, unmap->window,
                                    program->atoms[atomNetState]);
                xcb_delete_property(program->connection, unmap->window, program->atoms[atomState]);
            }
            break;
        default:
            break;
        }
        free(got);
    }
    xcb_flush(program->connection);
}

static void BecomeManager(const Program* program, const xcb_screen_t* screen)
{
    xcb_window_t check = xcb_generate_id(program->connection);
    xcb_create_window(program->connection, XCB_COPY_FROM_PARENT, check, program->root, -1, -1, 1, 1,
                      0, XCB_WINDOW_CLASS_INPUT_ONLY, screen->root_visual, 0, nullptr);
    const xcb_window_t named[2] = {program->root, check};
    for (int i = 0; i < 2; i++)
    {
        xcb_change_property(program->connection, XCB_PROP_MODE_REPLACE, named[i],
                            program->atoms[atomCheck], XCB_ATOM_WINDOW, 32, 1, &check);
    }
    const uint32_t mask = XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY;
    xcb_change_window_attributes(program->connection, program->root, XCB_CW_EVENT_MASK, &mask);
    xcb_flush(program->connection);
}

// Waits for the window manager that runs: until it has taken a window of the
// test's, since one that is starting names itself before it hears of
// windows. False when none does, as one that did not start.
static bool ManagerRuns(const Program* program, const xcb_screen_t* screen)
{
    uint64_t startNs = NowNs();
    bool taken = false;
    while (!taken && NowNs() - startNs < 5 * STEP_NS)
    {
        xcb_window_t window = xcb_generate_id(program->connection);
        xcb_create_window(program->connection, XCB_COPY_FROM_PARENT, window, program->root, 0, 0,
                          50, 50, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, screen->root_visual, 0,
                          nullptr);
        xcb_map_window(program->connection, window);
        uint64_t mappedNs = NowNs();
        while (!taken && NowNs() - mappedNs < STEP_NS / 10)
        {
            struct timespec pause = {0, 10000000};
            // hygiene: yields while the window manager starts, within the deadline
            (void)nanosleep(&pause, nullptr);
            taken = StateOf(program, window) == stateNormal;
        }
        xcb_destroy_window(program->connection, window);
        xcb_flush(program->connection);
    }
    return taken;
}

// Starts an X server on a display of its own choice and names it in
// DISPLAY: its process, or 0 where there is none.
static pid_t StartServer(void)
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
        execlp("Xvfb", "Xvfb", "-displayfd", number, "-screen", "0", "1280x800x24", "-nolisten",
               "tcp", (char*)nullptr);
        _exit(127);
    }
    (void)close(ends[1]);
    char display[16] = ":";
    // It writes its number and a newline once it takes connections.
    size_t length = 1;
    ssize_t got = 0;
    while (length < sizeof(display) - 1 &&
           (got = read(ends[0], display + length, sizeof(display) - 1 - length)) > 0 &&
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

// The program.

static xcb_window_t Handle(mwinContext* context, mwinWindowId window)
{
    mwinNativeHandles handles;
    return mwinWindow_GetNativeHandles(context, window, &handles) == mwin_success
               ? (xcb_window_t)handles.handles.x11.window
               : 0;
}

// Whether the window manager gave a window a mode.
static bool Given(const Program* program, xcb_window_t window, mwinWindowMode mode)
{
    if (mode == mwin_modeMinimized)
    {
        return StateOf(program, window) == stateIconic && Has(program, window, atomHidden);
    }
    bool maximized = Has(program, window, atomVertical) && Has(program, window, atomHorizontal);
    return StateOf(program, window) == stateNormal && !Has(program, window, atomHidden) &&
           Has(program, window, atomFullscreen) == (mode == mwin_modeBorderlessFullscreen) &&
           maximized == (mode == mwin_modeMaximized);
}

static bool Mapped(const Program* program, xcb_window_t window)
{
    xcb_get_window_attributes_reply_t* reply = xcb_get_window_attributes_reply(
        program->connection, xcb_get_window_attributes(program->connection, window), nullptr);
    bool mapped = reply != nullptr && reply->map_state != XCB_MAP_STATE_UNMAPPED;
    free(reply);
    return mapped;
}

static mwinResult Create(mwinContext* context, Program* program)
{
    const Case* window = &s_cases[program->at];
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){(float)WIDTH, (float)HEIGHT};
    def.mode = window->mode;
    def.visible = window->visible;
    def.style |= mwin_styleAlwaysOnTop;
    def.style &= window->fixed ? ~(mwinWindowStyle)mwin_styleResizable : def.style;
    program->phase = def.visible ? phaseShown : phaseMade;
    program->startNs = NowNs();
    program->outcome = -1;
    program->hides = 0;
    mwinResult made = mwinCreateWindow(context, &def, &program->window, &program->request);
    if (made != mwin_success || !window->atOnce)
    {
        return made;
    }
    if (window->asked >= 0)
    {
        return mwinWindow_RequestMode(context, program->window, (mwinWindowMode)window->asked,
                                      &program->request);
    }
    program->phase = phaseAsked;
    return mwinWindow_RequestVisible(context, program->window, false, &program->request);
}

// Whether the window manager is told to keep the window at its def's size.
static bool Bounded(const Program* program, xcb_window_t window)
{
    uint32_t hints[18] = {0};
    (void)Values(program, window, XCB_ATOM_WM_NORMAL_HINTS, hints, 18);
    return hints[5] == WIDTH && hints[6] == HEIGHT && hints[7] == WIDTH && hints[8] == HEIGHT;
}

static bool Placed(mwinPosition at)
{
    return at.x >= PLACE_X && at.x <= PLACE_X + FRAME && at.y >= PLACE_Y && at.y <= PLACE_Y + FRAME;
}

// Whether the phase's work is seen: the request answered, and the window as
// the window manager and the program are to have it.
static bool Settled(mwinContext* context, const Program* program)
{
    if (program->outcome < 0)
    {
        return false;
    }
    const Case* window = &s_cases[program->at];
    xcb_window_t handle = Handle(context, program->window);
    mwinWindowState state = {0};
    (void)!mwinWindow_GetState(context, program->window, &state);
    switch (program->phase)
    {
    case phaseMade:
        return state.mode == window->mode && StateOf(program, handle) == stateWithdrawn;
    case phaseAsked:
    case phaseHidden:
        return state.mode == window->shown && !state.visible && !Mapped(program, handle) &&
               StateOf(program, handle) == stateWithdrawn;
    case phaseShown:
    case phaseShownAgain:
        return state.mode == window->shown && Given(program, handle, window->shown) &&
               state.visible == (window->shown != mwin_modeMinimized) &&
               // A window manager may lift a fullscreen window without the state.
               (window->shown == mwin_modeBorderlessFullscreen ||
                Has(program, handle, atomAbove)) &&
               (!window->placed || Placed(state.position));
    case phaseBlinked:
        return program->hides > 0 && state.mode == window->shown && state.visible &&
               Given(program, handle, window->shown) &&
               (window->shown == mwin_modeBorderlessFullscreen || Has(program, handle, atomAbove));
    case phaseFullscreen:
        return state.mode == mwin_modeBorderlessFullscreen &&
               Given(program, handle, mwin_modeBorderlessFullscreen) &&
               state.size.width > (float)WIDTH;
    default:
        return state.mode == mwin_modeWindowed && state.visible &&
               Given(program, handle, mwin_modeWindowed) &&
               (!window->fixed || (Bounded(program, handle) && state.size.width == (float)WIDTH));
    }
}

static void Report(mwinContext* context, const Program* program, bool settled)
{
    static const char* const phases[] = {"made",        "asked",   "shown",      "hidden",
                                         "shown again", "blinked", "fullscreen", "windowed"};
    xcb_window_t handle = Handle(context, program->window);
    mwinWindowState state = {0};
    (void)!mwinWindow_GetState(context, program->window, &state);
    printf("%s, %s, %s: outcome %d, mode %d, visible %d, state %u, maximized %d, fullscreen %d, "
           "hidden %d, above %d, at %d %d, size %d\n",
           settled ? "ok" : "LATE", s_cases[program->at].what, phases[program->phase],
           program->outcome, (int)state.mode, state.visible, (unsigned)StateOf(program, handle),
           Has(program, handle, atomVertical), Has(program, handle, atomFullscreen),
           Has(program, handle, atomHidden), Has(program, handle, atomAbove), (int)state.position.x,
           (int)state.position.y, (int)state.size.width);
}

static void Advance(mwinContext* context, Program* program)
{
    const Case* window = &s_cases[program->at];
    mwinResult asked = mwin_success;
    program->outcome = -1;
    program->hides = 0;
    program->startNs = NowNs();
    if (program->phase == phaseMade && window->asked >= 0)
    {
        asked = mwinWindow_RequestMode(context, program->window, (mwinWindowMode)window->asked,
                                       &program->request);
        program->phase = phaseAsked;
    }
    else if (program->phase == phaseMade && window->placed)
    {
        asked = mwinWindow_RequestPosition(context, program->window,
                                           (mwinPosition){PLACE_X, PLACE_Y}, &program->request);
        program->phase = phaseAsked;
    }
    else if (program->phase == phaseShown || program->phase == phaseMade ||
             program->phase == phaseAsked || program->phase == phaseHidden)
    {
        asked = mwinWindow_RequestVisible(context, program->window, program->phase != phaseShown,
                                          &program->request);
        program->phase = program->phase == phaseShown    ? phaseHidden
                         : program->phase == phaseHidden ? phaseShownAgain
                                                         : phaseShown;
    }
    else if (program->phase == phaseShownAgain && window->shown != mwin_modeMinimized)
    {
        // Hidden and shown in one frame.
        asked = mwinWindow_RequestVisible(context, program->window, false, nullptr);
        CHECK(asked == mwin_success, "hidden");
        asked = mwinWindow_RequestVisible(context, program->window, true, &program->request);
        program->phase = phaseBlinked;
    }
    else if (program->phase == phaseBlinked && window->fixed)
    {
        asked = mwinWindow_RequestMode(context, program->window, mwin_modeBorderlessFullscreen,
                                       &program->request);
        program->phase = phaseFullscreen;
    }
    else if (program->phase == phaseShownAgain || program->phase == phaseBlinked ||
             program->phase == phaseFullscreen)
    {
        asked =
            mwinWindow_RequestMode(context, program->window, mwin_modeWindowed, &program->request);
        program->phase = phaseWindowed;
    }
    else
    {
        asked = mwinDestroyWindow(context, program->window);
        program->at += 1;
        if (asked == mwin_success && program->at < CASE_COUNT)
        {
            asked = Create(context, program);
        }
    }
    CHECK(asked == mwin_success, "the next step asked for");
}

static mwinResult Init(mwinContext* context, void* user)
{
    return Create(context, user);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        const mwinCompletion* completion = &event.data.completion;
        program->hides += event.kind == mwin_eventHidden;
        if (event.kind == mwin_eventRequestCompleted &&
            completion->request.index1 == program->request.index1 &&
            completion->request.generation == program->request.generation)
        {
            program->outcome = completion->outcome;
        }
    }
    if (program->manages)
    {
        Manage(program);
    }
    bool settled = Settled(context, program);
    if (settled || NowNs() - program->startNs > STEP_NS)
    {
        Report(context, program, settled);
        CHECK(settled && program->outcome == mwin_outcomeDone, s_cases[program->at].what);
        if (!settled && program->manages)
        {
            // Every later step would wait as long; the nightly job sees all.
            return mwin_frameStop;
        }
        Advance(context, program);
    }
    struct timespec pause = {0, 1000000};
    // hygiene: yields between frames; the wait ends on a report, within the deadline
    (void)nanosleep(&pause, nullptr);
    return program->at == CASE_COUNT ? mwin_frameStop : mwin_frameContinue;
}

int main(int argc, char** argv)
{
    static Program program;
    program.manages = argc < 2 || strcmp(argv[1], "running") != 0;
    pid_t server = program.manages ? StartServer() : 0;
    if (program.manages && server == 0)
    {
        // hygiene: no Xvfb here is a skip, and CI requires one
        return 77;
    }
    program.connection = xcb_connect(nullptr, nullptr);
    if (xcb_connection_has_error(program.connection) != 0)
    {
        (void)printf("FAIL: no connection to the X server on %s\n", getenv("DISPLAY"));
        return 1;
    }
    static const char* const names[atomCount] = {"WM_STATE",
                                                 "_NET_WM_STATE",
                                                 "_NET_WM_STATE_HIDDEN",
                                                 "_NET_WM_STATE_FULLSCREEN",
                                                 "_NET_WM_STATE_MAXIMIZED_VERT",
                                                 "_NET_WM_STATE_MAXIMIZED_HORZ",
                                                 "_NET_WM_STATE_ABOVE",
                                                 "WM_CHANGE_STATE",
                                                 "_NET_SUPPORTING_WM_CHECK"};
    for (int i = 0; i < atomCount; i++)
    {
        program.atoms[i] = Intern(program.connection, names[i]);
    }
    const xcb_screen_t* screen = xcb_setup_roots_iterator(xcb_get_setup(program.connection)).data;
    program.root = screen->root;
    if (program.manages)
    {
        BecomeManager(&program, screen);
    }
    else if (!ManagerRuns(&program, screen))
    {
        (void)printf("FAIL: no window manager runs\n");
        return 1;
    }
    unsetenv("WAYLAND_DISPLAY");
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success && program.at == CASE_COUNT, "the program runs");
    xcb_disconnect(program.connection);
    if (server != 0)
    {
        (void)kill(server, SIGTERM);
        (void)waitpid(server, nullptr, 0);
    }
    return s_failures == 0 ? 0 : 1;
}
