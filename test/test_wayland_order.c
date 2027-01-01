// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Requests in any order (any_order.h) of two Wayland windows, against a
// shell of the test's own on the compositor of wayland_server.h. It reads
// at once what comes and answers late, in any way, one configure for all
// that was asked by then, as compositors do. A round's way says whether it
// - answers a mode the window has already;
// - gives back the size from before a window filled the screen, or leaves it
//   to the client;
// - says something else once it has read a request for a mode, and grants it
//   after;
// - names a window's size in every configure: the one it knows, which is the
//   client's only once a picture in it was shown; and sends one as it hears of
//   another size, and as it shows one.
// The user has the shell change a window, or minimizes it by the button of
// its frame. What was asked last is what holds, by the shell and by the
// windows' state.
// Skipped (exit status 77) without XDG_RUNTIME_DIR or xkb data.

#include "any_order.h"
#include "test_harness.h"
#include "wayland_server.h"

#define ROLES         16
#define SCREEN_WIDTH  1280
#define SCREEN_HEIGHT 800
// The frame's buttons are the second part a window makes of it, and minimize
// is the first of them.
#define BUTTONS_PART 1
#define MINIMIZE_AT  10.0
#define LEFT_BUTTON  0x110u

// A round's way.
enum
{
    wayAnswersSame = 1,
    wayLeavesSize = 2,
    wayGrantsLater = 4,
    wayNamesSize = 8,
};

// A toplevel: what the client asked of it, and what it is owed.
typedef struct Role
{
    struct wl_resource* surface;
    struct wl_resource* xdgSurface;
    struct wl_resource* toplevel;
    // The title's first letter, the window's in a round.
    char name;
    bool maximized;
    bool fullscreen;
    bool minimized;
    bool configured;
    // A configure is due.
    bool due;
    // What was asked for last, to be granted once that configure was sent,
    // and whether it brings a minimized window back.
    bool grants;
    bool lifts;
    bool asksMaximized;
    bool asksFullscreen;
    int32_t geometry[4];
    // The size it had windowed, and whether it filled the screen as it was
    // configured last.
    int32_t own[2];
    bool filled;
    // The size it had as it was last shown.
    int32_t known[2];
    // The last configure sent to a window that did not fill the screen, and
    // whether the client acknowledged that or a later one last: what it says
    // of its size before is of one that filled it.
    uint32_t ownSerial;
    bool ownAcked;
} Role;

static Server s_server;
static Role s_roles[ROLES];
// Requests read since the last turn.
static int s_heard;
static int s_way;
// The server's turns, of which each so manieth shows what was drawn.
static int s_turns;
#define SHOWN_TURNS 4

static Role* RoleOf(const struct wl_resource* resource)
{
    for (int i = 0; i < ROLES && resource != nullptr; i++)
    {
        Role* role = &s_roles[i];
        if (role->surface == resource || role->xdgSurface == resource || role->toplevel == resource)
        {
            return role;
        }
    }
    return nullptr;
}

static Role* Named(char name)
{
    for (int i = 0; i < ROLES; i++)
    {
        if (s_roles[i].toplevel != nullptr && s_roles[i].name == name)
        {
            return &s_roles[i];
        }
    }
    return nullptr;
}

static void ToplevelGone(struct wl_resource* resource)
{
    Role* role = RoleOf(resource);
    if (role == nullptr)
    {
        return;
    }
    for (int i = 0; i < SERVER_PARTS; i++)
    {
        bool its = s_server.parts[i].parent == role->surface;
        s_server.parts[i].parent = its ? nullptr : s_server.parts[i].parent;
    }
    *role = (Role){0};
}

static void SetTitle(struct wl_client* client, struct wl_resource* resource, const char* title)
{
    (void)client;
    RoleOf(resource)->name = title[0];
}

// Gives a window what was asked for last. A state it has is answered in some
// rounds only.
static void Grant(Role* role)
{
    bool changes = role->maximized != role->asksMaximized ||
                   role->fullscreen != role->asksFullscreen || (role->lifts && role->minimized);
    role->maximized = role->asksMaximized;
    role->fullscreen = role->asksFullscreen;
    role->minimized = role->minimized && !role->lifts;
    role->due = role->due || changes || (s_way & wayAnswersSame) != 0;
    role->grants = false;
    role->lifts = false;
}

// Takes a state asked for, which brings a minimized window back: at once, or
// after a configure that knows nothing of it.
static void Take(struct wl_resource* resource, bool fullscreen, bool wanted)
{
    Role* role = RoleOf(resource);
    s_heard += 1;
    role->asksFullscreen = fullscreen ? wanted : role->asksFullscreen;
    role->asksMaximized = fullscreen ? role->asksMaximized : wanted;
    role->lifts = true;
    role->grants = role->configured && (s_way & wayGrantsLater) != 0;
    if (role->grants)
    {
        role->due = true;
        return;
    }
    Grant(role);
}

static void Maximize(struct wl_client* client, struct wl_resource* resource)
{
    (void)client;
    Take(resource, false, true);
}

static void Unmaximize(struct wl_client* client, struct wl_resource* resource)
{
    (void)client;
    Take(resource, false, false);
}

static void Fill(struct wl_client* client, struct wl_resource* resource, struct wl_resource* output)
{
    (void)client;
    (void)output;
    Take(resource, true, true);
}

static void Unfill(struct wl_client* client, struct wl_resource* resource)
{
    (void)client;
    Take(resource, true, false);
}

static void Minimize(struct wl_client* client, struct wl_resource* resource)
{
    (void)client;
    Role* role = RoleOf(resource);
    s_heard += 1;
    role->due = role->due || !role->minimized || (s_way & wayAnswersSame) != 0;
    role->minimized = true;
    role->lifts = false;
}

static void NoSeatRequest(struct wl_client* client, struct wl_resource* resource,
                          struct wl_resource* seat, uint32_t serial)
{
    (void)client;
    (void)resource;
    (void)seat;
    (void)serial;
}

static void NoResize(struct wl_client* client, struct wl_resource* resource,
                     struct wl_resource* seat, uint32_t serial, uint32_t edges)
{
    (void)edges;
    NoSeatRequest(client, resource, seat, serial);
}

static void NoMenu(struct wl_client* client, struct wl_resource* resource, struct wl_resource* seat,
                   uint32_t serial, int32_t x, int32_t y)
{
    (void)x;
    (void)y;
    NoSeatRequest(client, resource, seat, serial);
}

static void NoParent(struct wl_client* client, struct wl_resource* resource,
                     struct wl_resource* parent)
{
    (void)client;
    (void)resource;
    (void)parent;
}

static const struct xdg_toplevel_interface s_toplevel = {
    .destroy = ServerDestroyResource,
    .set_parent = NoParent,
    .set_title = SetTitle,
    .set_app_id = ServerNoString,
    .show_window_menu = NoMenu,
    .move = NoSeatRequest,
    .resize = NoResize,
    .set_max_size = ServerNoTwoInts,
    .set_min_size = ServerNoTwoInts,
    .set_maximized = Maximize,
    .unset_maximized = Unmaximize,
    .set_fullscreen = Fill,
    .unset_fullscreen = Unfill,
    .set_minimized = Minimize,
};

static void GetToplevel(struct wl_client* client, struct wl_resource* resource, uint32_t id)
{
    Role* role = RoleOf(resource);
    role->toplevel =
        wl_resource_create(client, &xdg_toplevel_interface, wl_resource_get_version(resource), id);
    wl_resource_set_implementation(role->toplevel, &s_toplevel, nullptr, ToplevelGone);
}

static void SetGeometry(struct wl_client* client, struct wl_resource* resource, int32_t x,
                        int32_t y, int32_t width, int32_t height)
{
    (void)client;
    Role* role = RoleOf(resource);
    if (role == nullptr)
    {
        return;
    }
    const int32_t geometry[4] = {x, y, width, height};
    memcpy(role->geometry, geometry, sizeof(geometry));
    if (!role->filled && !role->fullscreen && !role->maximized &&
        (role->ownAcked || !role->configured))
    {
        bool other = role->own[0] != width || role->own[1] != height;
        role->due = role->due || (other && role->configured && (s_way & wayNamesSize) != 0);
        role->own[0] = width;
        role->own[1] = height;
        if (!role->configured)
        {
            memcpy(role->known, role->own, sizeof(role->known));
        }
    }
}

static void Acknowledge(struct wl_client* client, struct wl_resource* resource, uint32_t serial)
{
    Role* role = RoleOf(resource);
    if (role != nullptr)
    {
        role->ownAcked = !role->filled && serial >= role->ownSerial;
    }
    ServerAck(client, resource, serial);
}

static const struct xdg_surface_interface s_xdgSurface = {
    .destroy = ServerDestroyResource,
    .get_toplevel = GetToplevel,
    .set_window_geometry = SetGeometry,
    .ack_configure = Acknowledge,
};

static void GetXdgSurface(struct wl_client* client, struct wl_resource* resource, uint32_t id,
                          struct wl_resource* surface)
{
    Role* role = nullptr;
    for (int i = 0; i < ROLES; i++)
    {
        role = role == nullptr && s_roles[i].surface == nullptr ? &s_roles[i] : role;
    }
    struct wl_resource* made =
        wl_resource_create(client, &xdg_surface_interface, wl_resource_get_version(resource), id);
    wl_resource_set_implementation(made, &s_xdgSurface, &s_server, nullptr);
    if (role != nullptr)
    {
        *role = (Role){.surface = surface, .xdgSurface = made};
    }
}

static const struct xdg_wm_base_interface s_wmBase = {
    .destroy = ServerDestroyResource,
    .get_xdg_surface = GetXdgSurface,
    .pong = ServerPong,
};

static void BindWmBase(struct wl_client* client, void* data, uint32_t version, uint32_t id)
{
    struct wl_resource* resource =
        wl_resource_create(client, &xdg_wm_base_interface, (int)version, id);
    wl_resource_set_implementation(resource, &s_wmBase, data, nullptr);
}

// A toplevel's first commit is owed its first configure.
static void Commit(struct wl_resource* surface)
{
    Role* role = RoleOf(surface);
    if (role != nullptr && role->toplevel != nullptr && !role->configured)
    {
        role->due = true;
        s_heard += 1;
    }
}

static void Configure(Role* role)
{
    struct wl_array states;
    wl_array_init(&states);
    const uint32_t kinds[] = {XDG_TOPLEVEL_STATE_ACTIVATED, XDG_TOPLEVEL_STATE_MAXIMIZED,
                              XDG_TOPLEVEL_STATE_FULLSCREEN};
    const bool are[] = {!role->minimized, role->maximized, role->fullscreen};
    for (int i = 0; i < 3; i++)
    {
        if (are[i])
        {
            *(uint32_t*)wl_array_add(&states, sizeof(uint32_t)) = kinds[i];
        }
    }
    bool fills = role->maximized || role->fullscreen;
    bool back = role->filled && !fills && (s_way & wayLeavesSize) == 0;
    bool names = (s_way & wayNamesSize) != 0 && role->configured && !role->filled && !fills;
    const int32_t* size = names ? role->known : role->own;
    int32_t width = fills ? SCREEN_WIDTH : (back || names ? size[0] : 0);
    int32_t height = fills ? SCREEN_HEIGHT : (back || names ? size[1] : 0);
    xdg_toplevel_send_configure(role->toplevel, width, height, &states);
    wl_array_release(&states);
    xdg_surface_send_configure(role->xdgSurface, ++s_server.serial);
    if (!fills && (role->filled || !role->configured))
    {
        role->ownSerial = s_server.serial;
        role->ownAcked = false;
    }
    role->filled = fills;
    role->configured = true;
    role->due = false;
}

static void BeginRound(Order* order, const Round* round)
{
    (void)order;
    pthread_mutex_lock(&s_server.lock);
    // The windows of the round before are gone, and with them what is kept
    // of their frames.
    memset(s_server.surfaces, 0, sizeof(s_server.surfaces));
    memset(s_server.parts, 0, sizeof(s_server.parts));
    s_server.shell.parts = 0;
    s_way = round->way;
    s_turns = 0;
    pthread_mutex_unlock(&s_server.lock);
}

// Reads all that has come, as a compositor does, and answers some.
static int Serve(Order* order, int most)
{
    (void)order;
    pthread_mutex_lock(&s_server.lock);
    wl_event_loop_dispatch(s_server.loop, 0);
    int did = 0;
    for (int i = 0; i < ROLES && did < most; i++)
    {
        Role* role = &s_roles[i];
        if (role->toplevel == nullptr || !(role->due || role->grants))
        {
            continue;
        }
        did += 1;
        if (!role->due)
        {
            Grant(role);
        }
        if (role->due)
        {
            Configure(role);
        }
    }
    if (++s_turns % SHOWN_TURNS == 0)
    {
        did += ServerShowFrames(&s_server);
        for (int i = 0; i < ROLES; i++)
        {
            Role* role = &s_roles[i];
            if (role->configured && role->ownAcked && !role->filled && !role->fullscreen &&
                !role->maximized)
            {
                // Also a size from while it had a mode that it has no more.
                role->own[0] = role->geometry[2];
                role->own[1] = role->geometry[3];
            }
            bool other = memcmp(role->known, role->own, sizeof(role->known)) != 0;
            role->due = role->due || (other && role->configured && (s_way & wayNamesSize) != 0);
            memcpy(role->known, role->own, sizeof(role->known));
        }
    }
    wl_display_flush_clients(s_server.display);
    did += s_heard;
    s_heard = 0;
    pthread_mutex_unlock(&s_server.lock);
    return did;
}

static mwinWindowMode ModeOf(const Role* role)
{
    return role->minimized    ? mwin_modeMinimized
           : role->fullscreen ? mwin_modeBorderlessFullscreen
           : role->maximized  ? mwin_modeMaximized
                              : mwin_modeWindowed;
}

// What the shell has of a window, a copy.
static Role RoleAt(int index)
{
    pthread_mutex_lock(&s_server.lock);
    const Role* role = Named((char)('A' + index));
    Role copy = role != nullptr ? *role : (Role){0};
    pthread_mutex_unlock(&s_server.lock);
    return copy;
}

static const char* WrongSize(const Wanted* wanted, const Role* role, const mwinWindowState* state)
{
    // The caption is above the content; one that fills the screen has none.
    float width = (float)role->geometry[2];
    float height = (float)(role->geometry[3] + role->geometry[1]);
    if (state->size.width != width || state->size.height != height)
    {
        return "the shell has another size than its state";
    }
    if (state->mode == mwin_modeWindowed && state->size.width >= (float)SCREEN_WIDTH)
    {
        return "a windowed window fills the screen";
    }
    mwinSize size = wanted->size >= 0 ? s_sizes[wanted->size] : s_madeSize;
    // A shell may give back another than the last, one that leaves it to the
    // window may not have it.
    bool own = wanted->plain || (state->mode == mwin_modeWindowed && (s_way & wayLeavesSize) != 0);
    return !own || (size.width == width && size.height == height)
               ? nullptr
               : "it has not the size asked for last";
}

static const char* Wrong(Order* order, mwinContext* context, int index)
{
    const Wanted* wanted = &order->wanted[index];
    Role role = RoleAt(index);
    mwinWindowState state = {0};
    if (mwinWindow_GetState(context, order->windows[index], &state) != mwin_success ||
        !state.created || role.toplevel == nullptr)
    {
        return "it is not made";
    }
    if (state.mode != ModeOf(&role))
    {
        return "the shell has it in another mode than its state";
    }
    if (!wanted->anyMode && state.mode != wanted->mode)
    {
        return "its state has not the mode asked for last";
    }
    if (state.visible != wanted->visible)
    {
        return wanted->visible ? "its state says hidden" : "its state says visible";
    }
    return WrongSize(wanted, &role, &state);
}

static void Tell(Order* order, mwinContext* context, int index)
{
    const Wanted* wanted = &order->wanted[index];
    Role role = RoleAt(index);
    mwinWindowState state = {0};
    (void)!mwinWindow_GetState(context, order->windows[index], &state);
    (void)printf("  %c: wanted visible %d, %s%s; its state: created %d, visible %d, %s, %d by %d; "
                 "the shell: %s, geometry %d by %d, a configure due %d\n",
                 'A' + index, wanted->visible, s_modeNames[wanted->mode],
                 wanted->anyMode ? " or another" : "", state.created, state.visible,
                 s_modeNames[state.mode], (int)state.size.width, (int)state.size.height,
                 s_modeNames[ModeOf(&role)], role.geometry[2], role.geometry[3], role.due);
}

// Wayland places no window, gives none the keyboard without xdg-activation
// and hides none that shows, though one that is not made yet is made hidden;
// a window is minimized only once it shows and sized only while it is
// windowed.
static bool Allows(Order* order, mwinContext* context, const Asked* asked, mwinOutcome outcome)
{
    Wanted* wanted = &order->wanted[asked->window];
    mwinWindowState state = {0};
    switch (asked->kind)
    {
    case stepHide:
        return outcome == mwin_outcomeUnsupported &&
               (asked->gone || (mwinWindow_GetState(context, order->windows[asked->window],
                                                    &state) == mwin_success &&
                                state.created));
    case stepPlace:
    case stepFocus:
    case stepStyle:
        return outcome == mwin_outcomeUnsupported;
    case stepSize:
        return outcome == mwin_outcomeDenied && (asked->gone || !wanted->plain);
    case stepMode:
        if (outcome == mwin_outcomeDenied && asked->value % 4 != mwin_modeMinimized)
        {
            // It is granted after all, later.
            return (s_way & wayGrantsLater) != 0;
        }
        // What was asked before it holds, or was refused as well.
        wanted->anyMode = true;
        return outcome == mwin_outcomeDenied;
    default:
        return false;
    }
}

// Clicks the minimize button of the frame of a window: false where it shows
// none.
static bool ClickMinimize(const Role* role)
{
    struct wl_resource* pointer = s_server.pointer;
    struct wl_resource* buttons = nullptr;
    int part = 0;
    for (int i = 0; i < s_server.shell.parts; i++)
    {
        if (s_server.parts[i].parent == role->surface)
        {
            buttons = part == BUTTONS_PART ? s_server.parts[i].surface : buttons;
            part += 1;
        }
    }
    if (pointer == nullptr || buttons == nullptr || role->minimized || role->fullscreen)
    {
        return false;
    }
    wl_pointer_send_enter(pointer, ++s_server.serial, buttons, wl_fixed_from_double(MINIMIZE_AT),
                          wl_fixed_from_double(MINIMIZE_AT));
    wl_pointer_send_frame(pointer);
    wl_pointer_send_button(pointer, ++s_server.serial, 1000, LEFT_BUTTON,
                           WL_POINTER_BUTTON_STATE_PRESSED);
    wl_pointer_send_frame(pointer);
    wl_pointer_send_button(pointer, ++s_server.serial, 1010, LEFT_BUTTON,
                           WL_POINTER_BUTTON_STATE_RELEASED);
    wl_pointer_send_frame(pointer);
    wl_pointer_send_leave(pointer, ++s_server.serial, buttons);
    wl_pointer_send_frame(pointer);
    wl_display_flush_clients(s_server.display);
    return true;
}

// The user has the shell give a window a mode, one it has configured, or
// minimizes it by its frame: that the shell did so it can tell no window.
static bool GiveMode(Order* order, mwinContext* context, int index, mwinWindowMode mode)
{
    (void)order;
    (void)context;
    pthread_mutex_lock(&s_server.lock);
    wl_event_loop_dispatch(s_server.loop, 0);
    Role* role = Named((char)('A' + index));
    bool gives = role != nullptr && role->configured;
    if (gives && mode == mwin_modeMinimized)
    {
        gives = ClickMinimize(role);
    }
    else if (gives)
    {
        role->minimized = false;
        role->fullscreen = mode == mwin_modeBorderlessFullscreen;
        role->maximized = mode == mwin_modeMaximized;
        role->asksFullscreen = role->fullscreen;
        role->asksMaximized = role->maximized;
        role->grants = false;
        role->lifts = false;
        role->due = true;
    }
    pthread_mutex_unlock(&s_server.lock);
    return gives;
}

int main(int argc, char** argv)
{
    const char* runtime = getenv("XDG_RUNTIME_DIR");
    if (runtime == nullptr || runtime[0] == '\0')
    {
        // hygiene: no Wayland display here is a skip, and CI requires one
        return 77;
    }
    if (!ServerStart(&s_server, "us", ""))
    {
        (void)printf("FAIL: the stand-in compositor did not start\n");
        return 1;
    }
    pthread_mutex_lock(&s_server.lock);
    wl_global_destroy(s_server.shellGlobal);
    wl_global_create(s_server.display, &xdg_wm_base_interface, 3, nullptr, BindWmBase);
    s_server.commit = Commit;
    pthread_mutex_unlock(&s_server.lock);
    static Order order;
    static const OrderServer server = {BeginRound, Serve, Wrong, Tell, Allows, GiveMode, true};
    order.server = &server;
    CHECK(RunOrder(&order, argc, argv), "requests in any order");
    ServerStop(&s_server);
    return s_failures == 0 ? 0 : 1;
}
