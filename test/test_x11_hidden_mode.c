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
// The window manager is the one that runs, or where none does, as on the
// fixture's Xvfb, a small one of the test's own, which lets go of a
// hidden window's state as EWMH asks.
// Skipped (exit status 77) without an X server.

#include "test_harness.h"
#include "x11_display.h"

#include "maul-window/event.h"
#include "maul-window/native.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <xcb/xcb.h>

#define STEP_NS 3000000000ull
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
    atomActive,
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
} Case;

static const Case s_cases[] = {
    {mwin_modeWindowed, false, -1, mwin_modeWindowed, "made hidden", false},
    {mwin_modeWindowed, false, -1, mwin_modeWindowed, "placed while hidden", true},
    {mwin_modeMaximized, false, -1, mwin_modeMaximized, "made hidden and maximized", false},
    {mwin_modeMinimized, false, -1, mwin_modeMinimized, "made hidden and minimized", false},
    {mwin_modeBorderlessFullscreen, false, -1, mwin_modeBorderlessFullscreen,
     "made hidden and fullscreen", false},
    {mwin_modeWindowed, false, mwin_modeMaximized, mwin_modeMaximized, "maximized while hidden",
     false},
    {mwin_modeMaximized, false, mwin_modeMinimized, mwin_modeMinimized, "minimized while hidden",
     false},
    {mwin_modeMinimized, false, mwin_modeWindowed, mwin_modeWindowed, "windowed while hidden",
     false},
    {mwin_modeMaximized, true, -1, mwin_modeMaximized, "made maximized", false},
    {mwin_modeMinimized, true, -1, mwin_modeMinimized, "made minimized", false},
};
#define CASE_COUNT (sizeof(s_cases) / sizeof(s_cases[0]))

typedef enum Phase
{
    phaseMade,
    phaseAsked,
    phaseShown,
    phaseHidden,
    phaseShownAgain,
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
    // The outcome of the request, -1 before it.
    int outcome;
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

static void Iconify(const Program* program, xcb_window_t window)
{
    xcb_unmap_window(program->connection, window);
    Put(program, window, stateIconic);
    Change(program, window, program->atoms[atomHidden], true);
}

static void OnMapRequest(const Program* program, xcb_window_t window)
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

static void OnMessage(const Program* program, const xcb_client_message_event_t* message)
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
    if (message->type == program->atoms[atomActive])
    {
        // Another test's window may ask for the keyboard meanwhile.
        xcb_set_input_focus(program->connection, XCB_INPUT_FOCUS_PARENT, message->window,
                            XCB_CURRENT_TIME);
    }
    if (message->type == program->atoms[atomNetState])
    {
        for (int i = 1; i <= 2; i++)
        {
            if (message->data.data32[i] != 0)
            {
                Change(program, message->window, message->data.data32[i],
                       message->data.data32[0] == 1);
            }
        }
    }
}

static void Manage(const Program* program)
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

// Whether a window manager runs; else the test becomes one.
static bool BecomeManager(Program* program, const xcb_screen_t* screen)
{
    uint32_t running = 0;
    if (Values(program, program->root, program->atoms[atomCheck], &running, 1) == 1)
    {
        return false;
    }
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
    return true;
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
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){320.0f, 200.0f};
    def.mode = s_cases[program->at].mode;
    def.visible = s_cases[program->at].visible;
    def.style |= mwin_styleAlwaysOnTop;
    program->phase = def.visible ? phaseShown : phaseMade;
    program->startNs = NowNs();
    program->outcome = -1;
    return mwinCreateWindow(context, &def, &program->window, &program->request);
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
    default:
        return state.mode == mwin_modeWindowed && state.visible &&
               Given(program, handle, mwin_modeWindowed);
    }
}

static void Report(mwinContext* context, const Program* program, bool settled)
{
    static const char* const phases[] = {"made",   "asked",       "shown",
                                         "hidden", "shown again", "windowed"};
    xcb_window_t handle = Handle(context, program->window);
    mwinWindowState state = {0};
    (void)!mwinWindow_GetState(context, program->window, &state);
    printf("%s, %s, %s: outcome %d, mode %d, visible %d, state %u, maximized %d, fullscreen %d, "
           "hidden %d, above %d, at %d %d\n",
           settled ? "ok" : "LATE", s_cases[program->at].what, phases[program->phase],
           program->outcome, (int)state.mode, state.visible, (unsigned)StateOf(program, handle),
           Has(program, handle, atomVertical), Has(program, handle, atomFullscreen),
           Has(program, handle, atomHidden), Has(program, handle, atomAbove), (int)state.position.x,
           (int)state.position.y);
}

static void Advance(mwinContext* context, Program* program)
{
    const Case* window = &s_cases[program->at];
    mwinResult asked = mwin_success;
    program->outcome = -1;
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
    else if (program->phase == phaseShownAgain)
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
        Advance(context, program);
    }
    struct timespec pause = {0, 1000000};
    // hygiene: yields between frames; the wait ends on a report, within the deadline
    (void)nanosleep(&pause, nullptr);
    return program->at == CASE_COUNT ? mwin_frameStop : mwin_frameContinue;
}

int main(void)
{
    DisplayRequired();
    static Program program;
    program.connection = DisplayConnect();
    static const char* const names[atomCount] = {"WM_STATE",
                                                 "_NET_WM_STATE",
                                                 "_NET_WM_STATE_HIDDEN",
                                                 "_NET_WM_STATE_FULLSCREEN",
                                                 "_NET_WM_STATE_MAXIMIZED_VERT",
                                                 "_NET_WM_STATE_MAXIMIZED_HORZ",
                                                 "_NET_WM_STATE_ABOVE",
                                                 "WM_CHANGE_STATE",
                                                 "_NET_ACTIVE_WINDOW",
                                                 "_NET_SUPPORTING_WM_CHECK"};
    for (int i = 0; i < atomCount; i++)
    {
        program.atoms[i] = Intern(program.connection, names[i]);
    }
    const xcb_screen_t* screen = xcb_setup_roots_iterator(xcb_get_setup(program.connection)).data;
    program.root = screen->root;
    program.manages = BecomeManager(&program, screen);
    unsetenv("WAYLAND_DISPLAY");
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success && program.at == CASE_COUNT, "the program runs");
    if (program.manages)
    {
        xcb_delete_property(program.connection, program.root, program.atoms[atomCheck]);
    }
    xcb_disconnect(program.connection);
    return s_failures == 0 ? 0 : 1;
}
