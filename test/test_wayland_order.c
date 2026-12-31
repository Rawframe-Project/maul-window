// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Requests in any order (any_order.h) of two Wayland windows, against a
// shell of the test's own on the compositor of wayland_server.h. It reads
// at once what comes and answers late, in any way, one configure for all
// that was asked by then, as compositors do; a round's way says whether it
// answers a mode the window has already, and whether it gives back the size
// from before a window filled the screen or leaves it to the client. What
// was asked last is what holds, by the shell and by the windows' state.
// Skipped (exit status 77) without XDG_RUNTIME_DIR or xkb data.

#include "any_order.h"
#include "test_harness.h"
#include "wayland_server.h"

#define ROLES         16
#define SCREEN_WIDTH  1280
#define SCREEN_HEIGHT 800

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
    int32_t geometry[4];
    // The size it had windowed, and whether it filled the screen as it was
    // configured last.
    int32_t own[2];
    bool filled;
} Role;

static Server s_server;
static Role s_roles[ROLES];
// Requests read since the last turn.
static int s_heard;
static int s_way;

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
    if (role != nullptr)
    {
        *role = (Role){0};
    }
}

static void SetTitle(struct wl_client* client, struct wl_resource* resource, const char* title)
{
    (void)client;
    RoleOf(resource)->name = title[0];
}

// Takes a state asked for; one the window has is answered in some rounds
// only. Any but minimizing brings a minimized window back.
static void Take(struct wl_resource* resource, bool* state, bool wanted)
{
    Role* role = RoleOf(resource);
    s_heard += 1;
    bool changes = *state != wanted || role->minimized;
    *state = wanted;
    role->minimized = state == &role->minimized && wanted;
    role->due = role->due || changes || (s_way & 1) != 0;
}

static void Maximize(struct wl_client* client, struct wl_resource* resource)
{
    (void)client;
    Take(resource, &RoleOf(resource)->maximized, true);
}

static void Unmaximize(struct wl_client* client, struct wl_resource* resource)
{
    (void)client;
    Take(resource, &RoleOf(resource)->maximized, false);
}

static void Fill(struct wl_client* client, struct wl_resource* resource, struct wl_resource* output)
{
    (void)client;
    (void)output;
    Take(resource, &RoleOf(resource)->fullscreen, true);
}

static void Unfill(struct wl_client* client, struct wl_resource* resource)
{
    (void)client;
    Take(resource, &RoleOf(resource)->fullscreen, false);
}

static void Minimize(struct wl_client* client, struct wl_resource* resource)
{
    (void)client;
    Take(resource, &RoleOf(resource)->minimized, true);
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
    if (!role->filled && !role->fullscreen && !role->maximized)
    {
        role->own[0] = width;
        role->own[1] = height;
    }
}

static const struct xdg_surface_interface s_xdgSurface = {
    .destroy = ServerDestroyResource,
    .get_toplevel = GetToplevel,
    .set_window_geometry = SetGeometry,
    .ack_configure = ServerAck,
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
    bool back = role->filled && !fills && (s_way & 2) == 0;
    int32_t width = fills ? SCREEN_WIDTH : (back ? role->own[0] : 0);
    int32_t height = fills ? SCREEN_HEIGHT : (back ? role->own[1] : 0);
    xdg_toplevel_send_configure(role->toplevel, width, height, &states);
    wl_array_release(&states);
    xdg_surface_send_configure(role->xdgSurface, ++s_server.serial);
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
        if (s_roles[i].due && s_roles[i].toplevel != nullptr)
        {
            Configure(&s_roles[i]);
            did += 1;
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
    bool own = wanted->plain || (state->mode == mwin_modeWindowed && (s_way & 2) != 0);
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
// and hides none that shows; a window is minimized only once it shows and
// sized only while it is windowed.
static bool Allows(Order* order, const Asked* asked, mwinOutcome outcome)
{
    Wanted* wanted = &order->wanted[asked->window];
    switch (asked->kind)
    {
    case stepPlace:
    case stepFocus:
    case stepHide:
    case stepStyle:
        return outcome == mwin_outcomeUnsupported;
    case stepSize:
        return outcome == mwin_outcomeDenied;
    case stepMode:
        // What was asked before it holds, or was refused as well.
        wanted->anyMode = true;
        return outcome == mwin_outcomeDenied && asked->value % 4 == mwin_modeMinimized;
    default:
        return false;
    }
}

// The user has the shell give a window a mode, one it has configured. That
// it minimized one no shell can tell, so the user does not.
static bool GiveMode(Order* order, mwinContext* context, int index, mwinWindowMode mode)
{
    (void)order;
    (void)context;
    pthread_mutex_lock(&s_server.lock);
    wl_event_loop_dispatch(s_server.loop, 0);
    Role* role = Named((char)('A' + index));
    bool gives = role != nullptr && role->configured && mode != mwin_modeMinimized;
    if (gives)
    {
        role->minimized = false;
        role->fullscreen = mode == mwin_modeBorderlessFullscreen;
        role->maximized = mode == mwin_modeMaximized;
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
