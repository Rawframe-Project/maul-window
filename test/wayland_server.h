// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A small Wayland compositor for the backend's input tests, on
// libwayland-server in a thread of the test: xdg-shell toplevels that
// are configured activated at their first commit; a seat with a
// keyboard whose keymap is compiled from RMLVO names, a pointer and a
// touch screen; subsurfaces and shared memory, with the shell requests
// a client's own frame makes; cursor shapes (the pointer's and a tablet
// tool's), cursor surfaces with the size, buffer scale and first pixel
// of their shared memory and, for a test that adds the viewporter,
// their viewport's destination; pointer constraints and relative
// motion, with what the client asked for kept in the Cursor state; and
// a text input whose committed state is kept in TextState. The test
// drives the seat through the Server functions, which take the server's
// lock; the thread dispatches the clients' requests between them.

#ifndef MAUL_WINDOW_TEST_WAYLAND_SERVER_H
#define MAUL_WINDOW_TEST_WAYLAND_SERVER_H

#include <cursor-shape-v1-server-protocol.h>
#include <fcntl.h>
#include <fractional-scale-v1-server-protocol.h>
#include <pointer-constraints-unstable-v1-server-protocol.h>
#include <pthread.h>
#include <relative-pointer-unstable-v1-server-protocol.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <text-input-unstable-v3-server-protocol.h>
#include <unistd.h>
#include <viewporter-server-protocol.h>
#include <wayland-server.h>
#include <xdg-shell-server-protocol.h>
#include <xkbcommon/xkbcommon.h>

// What the client last asked for of the pointer's cursor.
typedef struct Cursor
{
    // wp_cursor_shape_device_v1 shape, 0 before any, and a tablet
    // tool's.
    uint32_t shape;
    uint32_t toolShape;
    // set_cursor calls with no surface, which hide it.
    int hides;
    bool locked;
    bool confined;
    // set_cursor calls with a surface, and the last one's hotspot and
    // what its surface held: buffer size, buffer scale, first pixel and
    // viewport destination (0 for none); and whether a surface is what
    // shows, not a shape or nothing.
    int images;
    int32_t hotspotX;
    int32_t hotspotY;
    int32_t width;
    int32_t height;
    int32_t scale;
    uint32_t pixel;
    int32_t destinationWidth;
    int32_t destinationHeight;
    bool surfaceShown;
} Cursor;

// What a surface was last given: the buffer attached, null for none,
// a shared memory buffer's size and first pixel, its buffer scale and
// its viewport destination.
typedef struct SurfaceState
{
    struct wl_resource* surface;
    struct wl_resource* buffer;
    int32_t width;
    int32_t height;
    int32_t scale;
    uint32_t pixel;
    int32_t destinationWidth;
    int32_t destinationHeight;
} SurfaceState;

#define SERVER_SURFACES 32
// The frame callbacks kept, the latest.
#define SERVER_FRAMES 16

// The text input state the client last committed.
typedef struct TextState
{
    bool enabled;
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
    uint32_t commits;
    // The enable requests, which reset the input method's state.
    uint32_t enables;
} TextState;

// What the client asked of its toplevel's shell: the window geometry,
// and the moves, resizes, window menus and maximizations it started.
typedef struct Shell
{
    int32_t geometry[4];
    int moves;
    uint32_t resizeEdge;
    int menus;
    int maximizes;
    int unmaximizes;
    // The largest size the client last asked for, 0 for a free side.
    int32_t maxSize[2];
    // The subsurfaces made, with their surfaces and places.
    int parts;
} Shell;

#define SERVER_PARTS 24

// A buffer the client attached, and whether it has been destroyed
// since; past SERVER_BUFFERS, buffers are not followed.
typedef struct ServerBuffer
{
    struct wl_listener destroyed;
    struct wl_resource* buffer;
    bool gone;
} ServerBuffer;

#define SERVER_BUFFERS 64

typedef struct Server
{
    struct wl_display* display;
    struct wl_event_loop* loop;
    pthread_t thread;
    pthread_mutex_t lock;
    bool stop;
    const char* socket;
    // The keymap as text, and the last surface and keyboard made.
    char* keymap;
    size_t keymapSize;
    struct wl_resource* surface;
    struct wl_resource* toplevel;
    struct wl_resource* xdgSurface;
    struct wl_resource* keyboard;
    struct wl_resource* pointer;
    struct wl_resource* touch;
    struct wl_resource* relative;
    // The seat's global and the client's seat; the devices made and
    // released, and the seats released.
    struct wl_global* seatGlobal;
    struct wl_global* shapesGlobal;
    // The compositor's global, and the window's fractional scale object.
    struct wl_global* compositorGlobal;
    struct wl_resource* fractionalScale;
    struct wl_resource* seat;
    int devicesMade;
    int devicesReleased;
    int seatsReleased;
    Cursor cursor;
    SurfaceState surfaces[SERVER_SURFACES];
    struct wl_resource* textInput;
    // What the client asked for since its last commit, and what holds.
    TextState pendingText;
    TextState text;
    Shell shell;
    struct
    {
        struct wl_resource* surface;
        struct wl_resource* subsurface;
        // The surface it is a part of, which may be gone.
        struct wl_resource* parent;
        int32_t x;
        int32_t y;
    } parts[SERVER_PARTS];
    ServerBuffer buffers[SERVER_BUFFERS];
    int bufferCount;
    int32_t repeatRate;
    int32_t repeatDelay;
    uint32_t serial;
    bool configured;
    // Holds the first configure back until the client asked to be
    // maximized, and says so in it, as a compositor does that gathers what a
    // client asks before it answers.
    bool gathers;
    // Then does not maximize it all the same, as one that tiles windows.
    bool refuses;
    // The xdg-shell global, which a test with a shell of its own
    // replaces, and a test's hook on every surface commit, or null.
    struct wl_global* shellGlobal;
    void (*commit)(struct wl_resource* surface);
    // The frame callbacks asked for that are not done.
    struct wl_resource* frames[SERVER_FRAMES];
    int frameCount;
} Server;

static inline void ServerDestroyResource(struct wl_client* client, struct wl_resource* resource)
{
    (void)client;
    wl_resource_destroy(resource);
}

// A surface's state, made on first use; NULL past SERVER_SURFACES.
static inline SurfaceState* ServerSurfaceState(Server* server, struct wl_resource* surface)
{
    for (int i = 0; i < SERVER_SURFACES; i++)
    {
        if (server->surfaces[i].surface == nullptr)
        {
            server->surfaces[i] = (SurfaceState){.surface = surface, .scale = 1};
        }
        if (server->surfaces[i].surface == surface)
        {
            return &server->surfaces[i];
        }
    }
    return nullptr;
}

static inline void ServerBufferDestroyed(struct wl_listener* listener, void* data)
{
    (void)data;
    ServerBuffer* followed = wl_container_of(listener, followed, destroyed);
    followed->gone = true;
}

// Follows a buffer the client attached, once.
static inline void ServerFollowBuffer(Server* server, struct wl_resource* buffer)
{
    for (int i = 0; i < server->bufferCount; i++)
    {
        if (server->buffers[i].buffer == buffer && !server->buffers[i].gone)
        {
            return;
        }
    }
    if (server->bufferCount < SERVER_BUFFERS)
    {
        ServerBuffer* followed = &server->buffers[server->bufferCount++];
        followed->buffer = buffer;
        followed->gone = false;
        followed->destroyed.notify = ServerBufferDestroyed;
        wl_resource_add_destroy_listener(buffer, &followed->destroyed);
    }
}

static inline void ServerAttach(struct wl_client* client, struct wl_resource* resource,
                                struct wl_resource* buffer, int32_t x, int32_t y)
{
    (void)client;
    (void)x;
    (void)y;
    Server* server = wl_resource_get_user_data(resource);
    SurfaceState* state = ServerSurfaceState(server, resource);
    if (state != nullptr)
    {
        state->buffer = buffer;
    }
    if (buffer != nullptr)
    {
        ServerFollowBuffer(server, buffer);
    }
    struct wl_shm_buffer* shm = buffer != nullptr ? wl_shm_buffer_get(buffer) : nullptr;
    if (state == nullptr || shm == nullptr)
    {
        return;
    }
    wl_shm_buffer_begin_access(shm);
    state->width = wl_shm_buffer_get_width(shm);
    state->height = wl_shm_buffer_get_height(shm);
    memcpy(&state->pixel, wl_shm_buffer_get_data(shm), sizeof(state->pixel));
    wl_shm_buffer_end_access(shm);
}

static inline void ServerSetBufferScale(struct wl_client* client, struct wl_resource* resource,
                                        int32_t scale)
{
    (void)client;
    SurfaceState* state = ServerSurfaceState(wl_resource_get_user_data(resource), resource);
    if (state != nullptr)
    {
        state->scale = scale;
    }
}

static inline void ServerNoRect(struct wl_client* client, struct wl_resource* resource, int32_t x,
                                int32_t y, int32_t width, int32_t height)
{
    (void)client;
    (void)resource;
    (void)x;
    (void)y;
    (void)width;
    (void)height;
}

static inline void ServerNoInt(struct wl_client* client, struct wl_resource* resource,
                               int32_t value)
{
    (void)client;
    (void)resource;
    (void)value;
}

static inline void ServerNoTwoInts(struct wl_client* client, struct wl_resource* resource,
                                   int32_t a, int32_t b)
{
    (void)client;
    (void)resource;
    (void)a;
    (void)b;
}

static inline void ServerNoString(struct wl_client* client, struct wl_resource* resource,
                                  const char* text)
{
    (void)client;
    (void)resource;
    (void)text;
}

static inline void ServerNoRequest(struct wl_client* client, struct wl_resource* resource)
{
    (void)client;
    (void)resource;
}

static inline void ServerFirstConfigure(Server* server, bool maximized)
{
    server->configured = true;
    struct wl_array states;
    wl_array_init(&states);
    *(uint32_t*)wl_array_add(&states, sizeof(uint32_t)) = XDG_TOPLEVEL_STATE_ACTIVATED;
    if (maximized)
    {
        *(uint32_t*)wl_array_add(&states, sizeof(uint32_t)) = XDG_TOPLEVEL_STATE_MAXIMIZED;
    }
    xdg_toplevel_send_configure(server->toplevel, 0, 0, &states);
    wl_array_release(&states);
    xdg_surface_send_configure(server->xdgSurface, ++server->serial);
}

// A compositor that gathers answers once it has read all that came, the
// client's sync after its requests among it.
static inline void ServerAnswerGathered(void* data)
{
    Server* server = data;
    if (!server->configured && server->toplevel != nullptr)
    {
        ServerFirstConfigure(server, !server->refuses);
    }
}

// The first commit of a toplevel is answered with its first configure.
static inline void ServerCommit(struct wl_client* client, struct wl_resource* resource)
{
    (void)client;
    Server* server = wl_resource_get_user_data(resource);
    if (server->commit != nullptr)
    {
        server->commit(resource);
    }
    if (server->toplevel == nullptr || server->configured || resource != server->surface ||
        server->gathers)
    {
        return;
    }
    ServerFirstConfigure(server, false);
}

// Forgets a frame callback that is done or whose client is gone.
static inline void ServerFrameGone(struct wl_resource* frame)
{
    Server* server = wl_resource_get_user_data(frame);
    int kept = 0;
    for (int i = 0; i < server->frameCount; i++)
    {
        if (server->frames[i] != frame)
        {
            server->frames[kept++] = server->frames[i];
        }
    }
    server->frameCount = kept;
}

// A frame callback waits until the test shows the surface: the programs of
// these tests draw nothing.
static inline void ServerFrame(struct wl_client* client, struct wl_resource* resource, uint32_t id)
{
    Server* server = wl_resource_get_user_data(resource);
    if (server->frameCount == SERVER_FRAMES)
    {
        wl_resource_destroy(server->frames[0]);
    }
    struct wl_resource* frame = wl_resource_create(client, &wl_callback_interface, 1, id);
    wl_resource_set_implementation(frame, nullptr, server, ServerFrameGone);
    server->frames[server->frameCount++] = frame;
}

// Shows what a renderer would have drawn by now: every frame is done. The
// caller holds the lock.
static inline int ServerShowFrames(Server* server)
{
    int shown = 0;
    while (server->frameCount > 0)
    {
        wl_callback_send_done(server->frames[0], 0);
        wl_resource_destroy(server->frames[0]);
        shown += 1;
    }
    return shown;
}

static const struct wl_surface_interface s_serverSurface = {
    .destroy = ServerDestroyResource,
    .attach = ServerAttach,
    .damage = ServerNoRect,
    .frame = ServerFrame,
    .commit = ServerCommit,
    .set_buffer_transform = ServerNoInt,
    .set_buffer_scale = ServerSetBufferScale,
    .damage_buffer = ServerNoRect,
    .offset = ServerNoTwoInts,
};

static inline void ServerCreateSurface(struct wl_client* client, struct wl_resource* resource,
                                       uint32_t id)
{
    Server* server = wl_resource_get_user_data(resource);
    struct wl_resource* surface =
        wl_resource_create(client, &wl_surface_interface, wl_resource_get_version(resource), id);
    wl_resource_set_implementation(surface, &s_serverSurface, server, nullptr);
}

static const struct wl_compositor_interface s_serverCompositor = {
    .create_surface = ServerCreateSurface,
};

static inline void ServerBindCompositor(struct wl_client* client, void* data, uint32_t version,
                                        uint32_t id)
{
    struct wl_resource* resource =
        wl_resource_create(client, &wl_compositor_interface, version, id);
    wl_resource_set_implementation(resource, &s_serverCompositor, data, nullptr);
}

static inline void ServerSetOutput(struct wl_client* client, struct wl_resource* resource,
                                   struct wl_resource* output)
{
    (void)client;
    (void)resource;
    (void)output;
}

static inline void ServerMove(struct wl_client* client, struct wl_resource* resource,
                              struct wl_resource* seat, uint32_t serial)
{
    (void)client;
    (void)seat;
    (void)serial;
    Server* server = wl_resource_get_user_data(resource);
    server->shell.moves += 1;
}

static inline void ServerResize(struct wl_client* client, struct wl_resource* resource,
                                struct wl_resource* seat, uint32_t serial, uint32_t edges)
{
    (void)client;
    (void)seat;
    (void)serial;
    Server* server = wl_resource_get_user_data(resource);
    server->shell.resizeEdge = edges;
}

static inline void ServerMenu(struct wl_client* client, struct wl_resource* resource,
                              struct wl_resource* seat, uint32_t serial, int32_t x, int32_t y)
{
    (void)client;
    (void)seat;
    (void)serial;
    (void)x;
    (void)y;
    Server* server = wl_resource_get_user_data(resource);
    server->shell.menus += 1;
}

static inline void ServerMaximize(struct wl_client* client, struct wl_resource* resource)
{
    (void)client;
    Server* server = wl_resource_get_user_data(resource);
    server->shell.maximizes += 1;
    if (server->gathers && !server->configured)
    {
        (void)wl_event_loop_add_idle(server->loop, ServerAnswerGathered, server);
    }
}

static inline void ServerMaxSize(struct wl_client* client, struct wl_resource* resource,
                                 int32_t width, int32_t height)
{
    (void)client;
    Server* server = wl_resource_get_user_data(resource);
    server->shell.maxSize[0] = width;
    server->shell.maxSize[1] = height;
}

static inline void ServerUnmaximize(struct wl_client* client, struct wl_resource* resource)
{
    (void)client;
    Server* server = wl_resource_get_user_data(resource);
    server->shell.unmaximizes += 1;
}

static const struct xdg_toplevel_interface s_serverToplevel = {
    .destroy = ServerDestroyResource,
    .set_title = ServerNoString,
    .set_app_id = ServerNoString,
    .set_max_size = ServerMaxSize,
    .set_min_size = ServerNoTwoInts,
    .show_window_menu = ServerMenu,
    .move = ServerMove,
    .resize = ServerResize,
    .set_maximized = ServerMaximize,
    .unset_maximized = ServerUnmaximize,
    .set_fullscreen = ServerSetOutput,
    .unset_fullscreen = ServerNoRequest,
    .set_minimized = ServerNoRequest,
};

static inline void ServerGetToplevel(struct wl_client* client, struct wl_resource* resource,
                                     uint32_t id)
{
    Server* server = wl_resource_get_user_data(resource);
    server->toplevel =
        wl_resource_create(client, &xdg_toplevel_interface, wl_resource_get_version(resource), id);
    wl_resource_set_implementation(server->toplevel, &s_serverToplevel, server, nullptr);
    server->configured = false;
}

static inline void ServerAck(struct wl_client* client, struct wl_resource* resource,
                             uint32_t serial)
{
    (void)client;
    (void)resource;
    (void)serial;
}

static inline void ServerGeometry(struct wl_client* client, struct wl_resource* resource, int32_t x,
                                  int32_t y, int32_t width, int32_t height)
{
    (void)client;
    Server* server = wl_resource_get_user_data(resource);
    server->shell.geometry[0] = x;
    server->shell.geometry[1] = y;
    server->shell.geometry[2] = width;
    server->shell.geometry[3] = height;
}

static const struct xdg_surface_interface s_serverXdgSurface = {
    .destroy = ServerDestroyResource,
    .get_toplevel = ServerGetToplevel,
    .set_window_geometry = ServerGeometry,
    .ack_configure = ServerAck,
};

static inline void ServerGetXdgSurface(struct wl_client* client, struct wl_resource* resource,
                                       uint32_t id, struct wl_resource* surface)
{
    Server* server = wl_resource_get_user_data(resource);
    server->surface = surface;
    server->xdgSurface =
        wl_resource_create(client, &xdg_surface_interface, wl_resource_get_version(resource), id);
    wl_resource_set_implementation(server->xdgSurface, &s_serverXdgSurface, server, nullptr);
}

static inline void ServerPong(struct wl_client* client, struct wl_resource* resource,
                              uint32_t serial)
{
    (void)client;
    (void)resource;
    (void)serial;
}

static const struct xdg_wm_base_interface s_serverWmBase = {
    .destroy = ServerDestroyResource,
    .get_xdg_surface = ServerGetXdgSurface,
    .pong = ServerPong,
};

static inline void ServerBindWmBase(struct wl_client* client, void* data, uint32_t version,
                                    uint32_t id)
{
    struct wl_resource* resource = wl_resource_create(client, &xdg_wm_base_interface, version, id);
    wl_resource_set_implementation(resource, &s_serverWmBase, data, nullptr);
}

// A device gone, released by the client or with it; the server forgets
// it.
static inline void ServerDeviceReleased(struct wl_resource* resource)
{
    Server* server = wl_resource_get_user_data(resource);
    server->devicesReleased += 1;
    server->keyboard = server->keyboard == resource ? nullptr : server->keyboard;
    server->pointer = server->pointer == resource ? nullptr : server->pointer;
    server->touch = server->touch == resource ? nullptr : server->touch;
}

static inline void ServerSeatReleased(struct wl_resource* resource)
{
    Server* server = wl_resource_get_user_data(resource);
    server->seatsReleased += 1;
    server->seat = server->seat == resource ? nullptr : server->seat;
}

static const struct wl_keyboard_interface s_serverKeyboard = {
    .release = ServerDestroyResource,
};

// Sends the keymap through a memory file: sealed against changes, as
// current compositors do, or left unsealed, as older ones did.
static inline void ServerSendKeymapSealed(Server* server, bool sealed)
{
    int fd = memfd_create("keymap", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0 || ftruncate(fd, (off_t)server->keymapSize) != 0)
    {
        if (fd >= 0)
        {
            close(fd);
        }
        return;
    }
    void* map = mmap(nullptr, server->keymapSize, PROT_WRITE, MAP_SHARED, fd, 0);
    memcpy(map, server->keymap, server->keymapSize);
    munmap(map, server->keymapSize);
    if (sealed)
    {
        (void)fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL);
    }
    wl_keyboard_send_keymap(server->keyboard, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd,
                            (uint32_t)server->keymapSize);
    close(fd);
}

static inline void ServerSendKeymap(Server* server)
{
    ServerSendKeymapSealed(server, true);
}

// Sends the keymap from an unsealed file that claims a size of bytes,
// the file as long, past the keymap's text only zeros: what a sparse
// file of any size costs a compositor.
static inline void ServerSendSparseKeymap(Server* server, uint32_t bytes)
{
    pthread_mutex_lock(&server->lock);
    int fd = memfd_create("keymap", MFD_CLOEXEC);
    if (fd >= 0 && bytes >= server->keymapSize && ftruncate(fd, (off_t)bytes) == 0 &&
        write(fd, server->keymap, server->keymapSize) == (ssize_t)server->keymapSize)
    {
        wl_keyboard_send_keymap(server->keyboard, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, bytes);
        wl_display_flush_clients(server->display);
    }
    if (fd >= 0)
    {
        close(fd);
    }
    pthread_mutex_unlock(&server->lock);
}

// Sends the keymap again from an unsealed file, as an older compositor
// does, for a test.
static inline void ServerSendUnsealedKeymap(Server* server)
{
    pthread_mutex_lock(&server->lock);
    ServerSendKeymapSealed(server, false);
    wl_display_flush_clients(server->display);
    pthread_mutex_unlock(&server->lock);
}

// Sends a keymap that claims a page more than its file holds, a page of
// text with no NUL, as a broken or hostile compositor might: a client
// that reads all it was told reads past the file's end.
static inline void ServerSendShortKeymap(Server* server)
{
    pthread_mutex_lock(&server->lock);
    long page = sysconf(_SC_PAGESIZE);
    int fd = memfd_create("keymap", MFD_CLOEXEC);
    if (fd >= 0 && page > 0 && ftruncate(fd, (off_t)page) == 0)
    {
        void* map = mmap(nullptr, (size_t)page, PROT_WRITE, MAP_SHARED, fd, 0);
        if (map != MAP_FAILED)
        {
            memset(map, 'x', (size_t)page);
            munmap(map, (size_t)page);
            wl_keyboard_send_keymap(server->keyboard, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd,
                                    (uint32_t)page * 2u);
            wl_display_flush_clients(server->display);
        }
    }
    if (fd >= 0)
    {
        close(fd);
    }
    pthread_mutex_unlock(&server->lock);
}

static inline void ServerGetKeyboard(struct wl_client* client, struct wl_resource* resource,
                                     uint32_t id)
{
    Server* server = wl_resource_get_user_data(resource);
    server->keyboard =
        wl_resource_create(client, &wl_keyboard_interface, wl_resource_get_version(resource), id);
    wl_resource_set_implementation(server->keyboard, &s_serverKeyboard, server,
                                   ServerDeviceReleased);
    server->devicesMade += 1;
    ServerSendKeymap(server);
    wl_keyboard_send_repeat_info(server->keyboard, server->repeatRate, server->repeatDelay);
}

static inline void ServerSetCursor(struct wl_client* client, struct wl_resource* resource,
                                   uint32_t serial, struct wl_resource* surface, int32_t x,
                                   int32_t y)
{
    (void)client;
    (void)serial;
    Server* server = wl_resource_get_user_data(resource);
    server->cursor.hides += surface == nullptr;
    server->cursor.surfaceShown = surface != nullptr;
    SurfaceState* state = surface != nullptr ? ServerSurfaceState(server, surface) : nullptr;
    if (state != nullptr)
    {
        Cursor* cursor = &server->cursor;
        cursor->images += 1;
        cursor->hotspotX = x;
        cursor->hotspotY = y;
        cursor->width = state->width;
        cursor->height = state->height;
        cursor->scale = state->scale;
        cursor->pixel = state->pixel;
        cursor->destinationWidth = state->destinationWidth;
        cursor->destinationHeight = state->destinationHeight;
    }
}

static const struct wl_pointer_interface s_serverPointer = {
    .set_cursor = ServerSetCursor,
    .release = ServerDestroyResource,
};

static inline void ServerGetPointer(struct wl_client* client, struct wl_resource* resource,
                                    uint32_t id)
{
    Server* server = wl_resource_get_user_data(resource);
    server->pointer =
        wl_resource_create(client, &wl_pointer_interface, wl_resource_get_version(resource), id);
    wl_resource_set_implementation(server->pointer, &s_serverPointer, server, ServerDeviceReleased);
    server->devicesMade += 1;
}

static const struct wl_touch_interface s_serverTouch = {
    .release = ServerDestroyResource,
};

static inline void ServerGetTouch(struct wl_client* client, struct wl_resource* resource,
                                  uint32_t id)
{
    Server* server = wl_resource_get_user_data(resource);
    server->touch =
        wl_resource_create(client, &wl_touch_interface, wl_resource_get_version(resource), id);
    wl_resource_set_implementation(server->touch, &s_serverTouch, server, ServerDeviceReleased);
    server->devicesMade += 1;
}

static const struct wl_seat_interface s_serverSeat = {
    .get_pointer = ServerGetPointer,
    .get_keyboard = ServerGetKeyboard,
    .get_touch = ServerGetTouch,
    .release = ServerDestroyResource,
};

static inline void ServerBindSeat(struct wl_client* client, void* data, uint32_t version,
                                  uint32_t id)
{
    Server* server = data;
    struct wl_resource* resource = wl_resource_create(client, &wl_seat_interface, version, id);
    wl_resource_set_implementation(resource, &s_serverSeat, data, ServerSeatReleased);
    server->seat = resource;
    wl_seat_send_capabilities(resource, WL_SEAT_CAPABILITY_KEYBOARD | WL_SEAT_CAPABILITY_POINTER |
                                            WL_SEAT_CAPABILITY_TOUCH);
}

static inline void ServerSetShape(struct wl_client* client, struct wl_resource* resource,
                                  uint32_t serial, uint32_t shape)
{
    (void)client;
    (void)serial;
    Server* server = wl_resource_get_user_data(resource);
    server->cursor.shape = shape;
    server->cursor.surfaceShown = false;
}

static const struct wp_cursor_shape_device_v1_interface s_serverShapeDevice = {
    .destroy = ServerDestroyResource,
    .set_shape = ServerSetShape,
};

static inline void ServerGetShapeDevice(struct wl_client* client, struct wl_resource* resource,
                                        uint32_t id, struct wl_resource* pointer)
{
    (void)pointer;
    struct wl_resource* device = wl_resource_create(client, &wp_cursor_shape_device_v1_interface,
                                                    wl_resource_get_version(resource), id);
    wl_resource_set_implementation(device, &s_serverShapeDevice,
                                   wl_resource_get_user_data(resource), nullptr);
}

static inline void ServerSetToolShape(struct wl_client* client, struct wl_resource* resource,
                                      uint32_t serial, uint32_t shape)
{
    (void)client;
    (void)serial;
    Server* server = wl_resource_get_user_data(resource);
    server->cursor.toolShape = shape;
}

static const struct wp_cursor_shape_device_v1_interface s_serverToolShapeDevice = {
    .destroy = ServerDestroyResource,
    .set_shape = ServerSetToolShape,
};

static inline void ServerGetToolShapeDevice(struct wl_client* client, struct wl_resource* resource,
                                            uint32_t id, struct wl_resource* tool)
{
    (void)tool;
    struct wl_resource* device = wl_resource_create(client, &wp_cursor_shape_device_v1_interface,
                                                    wl_resource_get_version(resource), id);
    wl_resource_set_implementation(device, &s_serverToolShapeDevice,
                                   wl_resource_get_user_data(resource), nullptr);
}

static const struct wp_cursor_shape_manager_v1_interface s_serverShapes = {
    .destroy = ServerDestroyResource,
    .get_pointer = ServerGetShapeDevice,
    .get_tablet_tool_v2 = ServerGetToolShapeDevice,
};

static inline void ServerBindShapes(struct wl_client* client, void* data, uint32_t version,
                                    uint32_t id)
{
    struct wl_resource* resource =
        wl_resource_create(client, &wp_cursor_shape_manager_v1_interface, version, id);
    wl_resource_set_implementation(resource, &s_serverShapes, data, nullptr);
}

// A constraint ends when the client destroys it.
static inline void ServerEndLock(struct wl_resource* resource)
{
    Server* server = wl_resource_get_user_data(resource);
    server->cursor.locked = false;
}

static inline void ServerEndConfine(struct wl_resource* resource)
{
    Server* server = wl_resource_get_user_data(resource);
    server->cursor.confined = false;
}

static const struct zwp_locked_pointer_v1_interface s_serverLocked = {
    .destroy = ServerDestroyResource,
};

static const struct zwp_confined_pointer_v1_interface s_serverConfined = {
    .destroy = ServerDestroyResource,
};

static inline void ServerLock(struct wl_client* client, struct wl_resource* resource, uint32_t id,
                              struct wl_resource* surface, struct wl_resource* pointer,
                              struct wl_resource* region, uint32_t lifetime)
{
    (void)surface;
    (void)pointer;
    (void)region;
    (void)lifetime;
    Server* server = wl_resource_get_user_data(resource);
    struct wl_resource* locked = wl_resource_create(client, &zwp_locked_pointer_v1_interface,
                                                    wl_resource_get_version(resource), id);
    wl_resource_set_implementation(locked, &s_serverLocked, server, ServerEndLock);
    server->cursor.locked = true;
    zwp_locked_pointer_v1_send_locked(locked);
}

static inline void ServerConfine(struct wl_client* client, struct wl_resource* resource,
                                 uint32_t id, struct wl_resource* surface,
                                 struct wl_resource* pointer, struct wl_resource* region,
                                 uint32_t lifetime)
{
    (void)surface;
    (void)pointer;
    (void)region;
    (void)lifetime;
    Server* server = wl_resource_get_user_data(resource);
    struct wl_resource* confined = wl_resource_create(client, &zwp_confined_pointer_v1_interface,
                                                      wl_resource_get_version(resource), id);
    wl_resource_set_implementation(confined, &s_serverConfined, server, ServerEndConfine);
    server->cursor.confined = true;
    zwp_confined_pointer_v1_send_confined(confined);
}

static const struct zwp_pointer_constraints_v1_interface s_serverConstraints = {
    .destroy = ServerDestroyResource,
    .lock_pointer = ServerLock,
    .confine_pointer = ServerConfine,
};

static inline void ServerBindConstraints(struct wl_client* client, void* data, uint32_t version,
                                         uint32_t id)
{
    struct wl_resource* resource =
        wl_resource_create(client, &zwp_pointer_constraints_v1_interface, version, id);
    wl_resource_set_implementation(resource, &s_serverConstraints, data, nullptr);
}

static const struct zwp_relative_pointer_v1_interface s_serverRelative = {
    .destroy = ServerDestroyResource,
};

static inline void ServerGetRelative(struct wl_client* client, struct wl_resource* resource,
                                     uint32_t id, struct wl_resource* pointer)
{
    (void)pointer;
    Server* server = wl_resource_get_user_data(resource);
    server->relative = wl_resource_create(client, &zwp_relative_pointer_v1_interface,
                                          wl_resource_get_version(resource), id);
    wl_resource_set_implementation(server->relative, &s_serverRelative, server, nullptr);
}

static const struct zwp_relative_pointer_manager_v1_interface s_serverRelatives = {
    .destroy = ServerDestroyResource,
    .get_relative_pointer = ServerGetRelative,
};

static inline void ServerBindRelatives(struct wl_client* client, void* data, uint32_t version,
                                       uint32_t id)
{
    struct wl_resource* resource =
        wl_resource_create(client, &zwp_relative_pointer_manager_v1_interface, version, id);
    wl_resource_set_implementation(resource, &s_serverRelatives, data, nullptr);
}

static inline void ServerEnableText(struct wl_client* client, struct wl_resource* resource)
{
    (void)client;
    Server* server = wl_resource_get_user_data(resource);
    server->pendingText.enabled = true;
    server->pendingText.enables += 1;
}

static inline void ServerDisableText(struct wl_client* client, struct wl_resource* resource)
{
    (void)client;
    Server* server = wl_resource_get_user_data(resource);
    server->pendingText.enabled = false;
}

static inline void ServerContentType(struct wl_client* client, struct wl_resource* resource,
                                     uint32_t hint, uint32_t purpose)
{
    (void)client;
    (void)resource;
    (void)hint;
    (void)purpose;
}

static inline void ServerCaret(struct wl_client* client, struct wl_resource* resource, int32_t x,
                               int32_t y, int32_t width, int32_t height)
{
    (void)client;
    Server* server = wl_resource_get_user_data(resource);
    server->pendingText.x = x;
    server->pendingText.y = y;
    server->pendingText.width = width;
    server->pendingText.height = height;
}

static inline void ServerCommitText(struct wl_client* client, struct wl_resource* resource)
{
    (void)client;
    Server* server = wl_resource_get_user_data(resource);
    server->pendingText.commits = server->text.commits + 1;
    server->text = server->pendingText;
}

static const struct zwp_text_input_v3_interface s_serverTextInput = {
    .destroy = ServerDestroyResource,
    .enable = ServerEnableText,
    .disable = ServerDisableText,
    .set_content_type = ServerContentType,
    .set_cursor_rectangle = ServerCaret,
    .commit = ServerCommitText,
};

static inline void ServerGetTextInput(struct wl_client* client, struct wl_resource* resource,
                                      uint32_t id, struct wl_resource* seat)
{
    (void)seat;
    Server* server = wl_resource_get_user_data(resource);
    server->textInput = wl_resource_create(client, &zwp_text_input_v3_interface,
                                           wl_resource_get_version(resource), id);
    wl_resource_set_implementation(server->textInput, &s_serverTextInput, server, nullptr);
}

static const struct zwp_text_input_manager_v3_interface s_serverTextInputs = {
    .destroy = ServerDestroyResource,
    .get_text_input = ServerGetTextInput,
};

static inline void ServerBindTextInputs(struct wl_client* client, void* data, uint32_t version,
                                        uint32_t id)
{
    struct wl_resource* resource =
        wl_resource_create(client, &zwp_text_input_manager_v3_interface, version, id);
    wl_resource_set_implementation(resource, &s_serverTextInputs, data, nullptr);
}

static inline void ServerPosition(struct wl_client* client, struct wl_resource* resource, int32_t x,
                                  int32_t y)
{
    (void)client;
    Server* server = wl_resource_get_user_data(resource);
    for (int i = 0; i < server->shell.parts; i++)
    {
        if (server->parts[i].subsurface == resource)
        {
            server->parts[i].x = x;
            server->parts[i].y = y;
        }
    }
}

static const struct wl_subsurface_interface s_serverSubsurface = {
    .destroy = ServerDestroyResource,
    .set_position = ServerPosition,
    .set_sync = ServerNoRequest,
    .set_desync = ServerNoRequest,
};

static inline void ServerGetSubsurface(struct wl_client* client, struct wl_resource* resource,
                                       uint32_t id, struct wl_resource* surface,
                                       struct wl_resource* parent)
{
    Server* server = wl_resource_get_user_data(resource);
    struct wl_resource* subsurface =
        wl_resource_create(client, &wl_subsurface_interface, wl_resource_get_version(resource), id);
    wl_resource_set_implementation(subsurface, &s_serverSubsurface, server, nullptr);
    if (server->shell.parts < SERVER_PARTS)
    {
        int index = server->shell.parts++;
        server->parts[index].surface = surface;
        server->parts[index].subsurface = subsurface;
        server->parts[index].parent = parent;
        return;
    }
    (void)printf("the stand-in compositor keeps no more than %d parts\n", SERVER_PARTS);
}

static const struct wl_subcompositor_interface s_serverSubcompositor = {
    .destroy = ServerDestroyResource,
    .get_subsurface = ServerGetSubsurface,
};

static inline void ServerBindSubcompositor(struct wl_client* client, void* data, uint32_t version,
                                           uint32_t id)
{
    struct wl_resource* resource =
        wl_resource_create(client, &wl_subcompositor_interface, version, id);
    wl_resource_set_implementation(resource, &s_serverSubcompositor, data, nullptr);
}

static inline void* ServerRun(void* data)
{
    Server* server = data;
    for (;;)
    {
        pthread_mutex_lock(&server->lock);
        bool stop = server->stop;
        if (!stop)
        {
            wl_event_loop_dispatch(server->loop, 0);
            wl_display_flush_clients(server->display);
        }
        pthread_mutex_unlock(&server->lock);
        if (stop)
        {
            return nullptr;
        }
        struct timespec pause = {0, 200000};
        // hygiene: the compositor's thread lets go of its lock between polls
        (void)nanosleep(&pause, nullptr);
    }
}

// Compiles the keymap from RMLVO names. False without xkb data.
static inline bool ServerCompileKeymap(Server* server, const char* layout, const char* variant)
{
    struct xkb_context* context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    struct xkb_rule_names names = {"evdev", "pc105", layout, variant, nullptr};
    struct xkb_keymap* keymap =
        context != nullptr ? xkb_keymap_new_from_names(context, &names, 0) : nullptr;
    if (keymap != nullptr)
    {
        server->keymap = xkb_keymap_get_as_string(keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
        server->keymapSize = strlen(server->keymap) + 1;
        xkb_keymap_unref(keymap);
    }
    if (context != nullptr)
    {
        xkb_context_unref(context);
    }
    return server->keymap != nullptr;
}

static inline void ServerSetSource(struct wl_client* client, struct wl_resource* resource,
                                   wl_fixed_t x, wl_fixed_t y, wl_fixed_t width, wl_fixed_t height)
{
    (void)client;
    (void)resource;
    (void)x;
    (void)y;
    (void)width;
    (void)height;
}

static inline void ServerSetDestination(struct wl_client* client, struct wl_resource* resource,
                                        int32_t width, int32_t height)
{
    (void)client;
    SurfaceState* state = wl_resource_get_user_data(resource);
    if (state != nullptr)
    {
        state->destinationWidth = width;
        state->destinationHeight = height;
    }
}

static const struct wp_viewport_interface s_serverViewport = {
    .destroy = ServerDestroyResource,
    .set_source = ServerSetSource,
    .set_destination = ServerSetDestination,
};

static inline void ServerGetViewport(struct wl_client* client, struct wl_resource* resource,
                                     uint32_t id, struct wl_resource* surface)
{
    Server* server = wl_resource_get_user_data(resource);
    struct wl_resource* viewport =
        wl_resource_create(client, &wp_viewport_interface, wl_resource_get_version(resource), id);
    wl_resource_set_implementation(viewport, &s_serverViewport, ServerSurfaceState(server, surface),
                                   nullptr);
}

static const struct wp_viewporter_interface s_serverViewporter = {
    .destroy = ServerDestroyResource,
    .get_viewport = ServerGetViewport,
};

static inline void ServerBindViewporter(struct wl_client* client, void* data, uint32_t version,
                                        uint32_t id)
{
    struct wl_resource* resource =
        wl_resource_create(client, &wp_viewporter_interface, (int)version, id);
    wl_resource_set_implementation(resource, &s_serverViewporter, data, nullptr);
}

// Offers the viewporter, for a test that wants it, before the client
// connects.
static inline void ServerAddViewporter(Server* server)
{
    pthread_mutex_lock(&server->lock);
    wl_global_create(server->display, &wp_viewporter_interface, 1, server, ServerBindViewporter);
    pthread_mutex_unlock(&server->lock);
}

// Offers wl_compositor 6, whose surfaces hear a preferred buffer scale,
// in place of 4, before the client connects.
static inline void ServerOfferCompositor6(Server* server)
{
    pthread_mutex_lock(&server->lock);
    wl_global_destroy(server->compositorGlobal);
    server->compositorGlobal = wl_global_create(server->display, &wl_compositor_interface, 6,
                                                server, ServerBindCompositor);
    pthread_mutex_unlock(&server->lock);
}

static const struct wp_fractional_scale_v1_interface s_serverFractionalScale = {
    .destroy = ServerDestroyResource,
};

static inline void ServerGetFractionalScale(struct wl_client* client, struct wl_resource* resource,
                                            uint32_t id, struct wl_resource* surface)
{
    (void)surface;
    Server* server = wl_resource_get_user_data(resource);
    server->fractionalScale = wl_resource_create(client, &wp_fractional_scale_v1_interface,
                                                 wl_resource_get_version(resource), id);
    wl_resource_set_implementation(server->fractionalScale, &s_serverFractionalScale, server,
                                   nullptr);
}

static const struct wp_fractional_scale_manager_v1_interface s_serverFractionalManager = {
    .destroy = ServerDestroyResource,
    .get_fractional_scale = ServerGetFractionalScale,
};

static inline void ServerBindFractionalManager(struct wl_client* client, void* data,
                                               uint32_t version, uint32_t id)
{
    struct wl_resource* resource =
        wl_resource_create(client, &wp_fractional_scale_manager_v1_interface, (int)version, id);
    wl_resource_set_implementation(resource, &s_serverFractionalManager, data, nullptr);
}

// Offers fractional scaling, for a test that wants it, before the client
// connects; the client uses it only with the viewporter.
static inline void ServerAddFractionalScale(Server* server)
{
    pthread_mutex_lock(&server->lock);
    wl_global_create(server->display, &wp_fractional_scale_manager_v1_interface, 1, server,
                     ServerBindFractionalManager);
    pthread_mutex_unlock(&server->lock);
}

// Tells the window its preferred scale in 120ths, through fractional
// scaling.
static inline void ServerPreferScale(Server* server, uint32_t scale120)
{
    pthread_mutex_lock(&server->lock);
    if (server->fractionalScale != nullptr)
    {
        wp_fractional_scale_v1_send_preferred_scale(server->fractionalScale, scale120);
        wl_display_flush_clients(server->display);
    }
    pthread_mutex_unlock(&server->lock);
}

// Tells the window's surface its preferred buffer scale (wl_compositor 6).
static inline void ServerPreferBufferScale(Server* server, int32_t factor)
{
    pthread_mutex_lock(&server->lock);
    if (server->surface != nullptr && wl_resource_get_version(server->surface) >= 6)
    {
        wl_surface_send_preferred_buffer_scale(server->surface, factor);
        wl_display_flush_clients(server->display);
    }
    pthread_mutex_unlock(&server->lock);
}

// Takes the cursor shape protocol away, for a test that wants cursors
// from a theme, before the client connects.
static inline void ServerRemoveShapes(Server* server)
{
    pthread_mutex_lock(&server->lock);
    wl_global_destroy(server->shapesGlobal);
    server->shapesGlobal = nullptr;
    pthread_mutex_unlock(&server->lock);
}

// Lets go what a start that failed partway made.
static inline bool ServerAbandon(Server* server)
{
    if (server->display != nullptr)
    {
        wl_display_destroy(server->display);
    }
    free(server->keymap);
    *server = (Server){0};
    return false;
}

// Starts the compositor on a new socket, which WAYLAND_DISPLAY then
// names. False when it cannot.
static inline bool ServerStart(Server* server, const char* layout, const char* variant)
{
    *server = (Server){.repeatRate = 50, .repeatDelay = 40};
    if (!ServerCompileKeymap(server, layout, variant))
    {
        return false;
    }
    server->display = wl_display_create();
    server->socket =
        server->display != nullptr ? wl_display_add_socket_auto(server->display) : nullptr;
    if (server->socket == nullptr)
    {
        return ServerAbandon(server);
    }
    server->loop = wl_display_get_event_loop(server->display);
    server->compositorGlobal = wl_global_create(server->display, &wl_compositor_interface, 4,
                                                server, ServerBindCompositor);
    server->shellGlobal =
        wl_global_create(server->display, &xdg_wm_base_interface, 5, server, ServerBindWmBase);
    server->seatGlobal =
        wl_global_create(server->display, &wl_seat_interface, 8, server, ServerBindSeat);
    server->shapesGlobal = wl_global_create(server->display, &wp_cursor_shape_manager_v1_interface,
                                            1, server, ServerBindShapes);
    wl_global_create(server->display, &zwp_pointer_constraints_v1_interface, 1, server,
                     ServerBindConstraints);
    wl_global_create(server->display, &zwp_relative_pointer_manager_v1_interface, 1, server,
                     ServerBindRelatives);
    wl_global_create(server->display, &zwp_text_input_manager_v3_interface, 1, server,
                     ServerBindTextInputs);
    wl_global_create(server->display, &wl_subcompositor_interface, 1, server,
                     ServerBindSubcompositor);
    wl_display_init_shm(server->display);
    setenv("WAYLAND_DISPLAY", server->socket, 1);
    pthread_mutex_init(&server->lock, nullptr);
    if (pthread_create(&server->thread, nullptr, ServerRun, server) != 0)
    {
        pthread_mutex_destroy(&server->lock);
        return ServerAbandon(server);
    }
    return true;
}

static inline void ServerStop(Server* server)
{
    pthread_mutex_lock(&server->lock);
    server->stop = true;
    pthread_mutex_unlock(&server->lock);
    pthread_join(server->thread, nullptr);
    wl_display_destroy_clients(server->display);
    wl_display_destroy(server->display);
    pthread_mutex_destroy(&server->lock);
    free(server->keymap);
}

// The seat's keyboard focus comes to the last surface made.
static inline void ServerEnter(Server* server)
{
    pthread_mutex_lock(&server->lock);
    struct wl_array keys;
    wl_array_init(&keys);
    wl_keyboard_send_enter(server->keyboard, ++server->serial, server->surface, &keys);
    wl_keyboard_send_modifiers(server->keyboard, ++server->serial, 0, 0, 0, 0);
    wl_array_release(&keys);
    wl_display_flush_clients(server->display);
    pthread_mutex_unlock(&server->lock);
}

static inline void ServerLeave(Server* server)
{
    pthread_mutex_lock(&server->lock);
    wl_keyboard_send_leave(server->keyboard, ++server->serial, server->surface);
    wl_display_flush_clients(server->display);
    pthread_mutex_unlock(&server->lock);
}

// A key by its evdev code, and the modifier state and layout group.
static inline void ServerKey(Server* server, uint32_t evdev, bool pressed)
{
    pthread_mutex_lock(&server->lock);
    wl_keyboard_send_key(server->keyboard, ++server->serial, 1000, evdev,
                         pressed ? WL_KEYBOARD_KEY_STATE_PRESSED : WL_KEYBOARD_KEY_STATE_RELEASED);
    wl_display_flush_clients(server->display);
    pthread_mutex_unlock(&server->lock);
}

static inline void ServerModifiers(Server* server, uint32_t depressed, uint32_t group)
{
    pthread_mutex_lock(&server->lock);
    wl_keyboard_send_modifiers(server->keyboard, ++server->serial, depressed, 0, 0, group);
    wl_display_flush_clients(server->display);
    pthread_mutex_unlock(&server->lock);
}

// Pointer events, each in a frame of its own unless noted. The pointer
// enters a surface, the toplevel's content where none is named.
static inline void ServerPointerEnterOn(Server* server, struct wl_resource* surface, double x,
                                        double y)
{
    pthread_mutex_lock(&server->lock);
    wl_pointer_send_enter(server->pointer, ++server->serial,
                          surface != nullptr ? surface : server->surface, wl_fixed_from_double(x),
                          wl_fixed_from_double(y));
    wl_pointer_send_frame(server->pointer);
    wl_display_flush_clients(server->display);
    pthread_mutex_unlock(&server->lock);
}

static inline void ServerPointerEnter(Server* server, double x, double y)
{
    ServerPointerEnterOn(server, nullptr, x, y);
}

static inline void ServerPointerLeaveFrom(Server* server, struct wl_resource* surface)
{
    pthread_mutex_lock(&server->lock);
    wl_pointer_send_leave(server->pointer, ++server->serial,
                          surface != nullptr ? surface : server->surface);
    wl_pointer_send_frame(server->pointer);
    wl_display_flush_clients(server->display);
    pthread_mutex_unlock(&server->lock);
}

// Two motions in one frame, of which the program sees the last.
static inline void ServerPointerMotion(Server* server, double x, double y)
{
    pthread_mutex_lock(&server->lock);
    wl_pointer_send_motion(server->pointer, 1000, wl_fixed_from_double(x - 5.0),
                           wl_fixed_from_double(y - 5.0));
    wl_pointer_send_motion(server->pointer, 1000, wl_fixed_from_double(x), wl_fixed_from_double(y));
    wl_pointer_send_frame(server->pointer);
    wl_display_flush_clients(server->display);
    pthread_mutex_unlock(&server->lock);
}

static inline void ServerButton(Server* server, uint32_t button, bool pressed)
{
    pthread_mutex_lock(&server->lock);
    wl_pointer_send_button(server->pointer, ++server->serial, 1000, button,
                           pressed ? WL_POINTER_BUTTON_STATE_PRESSED
                                   : WL_POINTER_BUTTON_STATE_RELEASED);
    wl_pointer_send_frame(server->pointer);
    wl_display_flush_clients(server->display);
    pthread_mutex_unlock(&server->lock);
}

// A wheel turn toward the user by steps120 120ths of a detent, with a
// continuous distance of as many units, which the program must not
// count as well.
static inline void ServerWheel(Server* server, int32_t steps120)
{
    pthread_mutex_lock(&server->lock);
    wl_pointer_send_axis_source(server->pointer, WL_POINTER_AXIS_SOURCE_WHEEL);
    wl_pointer_send_axis_value120(server->pointer, WL_POINTER_AXIS_VERTICAL_SCROLL, steps120);
    wl_pointer_send_axis(server->pointer, 1000, WL_POINTER_AXIS_VERTICAL_SCROLL,
                         wl_fixed_from_int(steps120));
    wl_pointer_send_frame(server->pointer);
    wl_display_flush_clients(server->display);
    pthread_mutex_unlock(&server->lock);
}

// A wheel turn on an axis, in a frame: by value120 120ths of a detent,
// or by discrete detents as a compositor of wl_pointer 5 to 7 sends
// them, with a continuous distance; zeros are left out.
static inline void ServerAxisTurn(Server* server, uint32_t axis, int32_t value120, int32_t discrete,
                                  double distance)
{
    pthread_mutex_lock(&server->lock);
    wl_pointer_send_axis_source(server->pointer, WL_POINTER_AXIS_SOURCE_WHEEL);
    if (value120 != 0)
    {
        wl_pointer_send_axis_value120(server->pointer, axis, value120);
    }
    if (discrete != 0)
    {
        wl_pointer_send_axis_discrete(server->pointer, axis, discrete);
    }
    wl_pointer_send_axis(server->pointer, 1000, axis, wl_fixed_from_double(distance));
    wl_pointer_send_frame(server->pointer);
    wl_display_flush_clients(server->display);
    pthread_mutex_unlock(&server->lock);
}

// Two high-resolution wheel turns in one frame, each of steps120.
static inline void ServerWheelTwice(Server* server, int32_t steps120)
{
    pthread_mutex_lock(&server->lock);
    wl_pointer_send_axis_source(server->pointer, WL_POINTER_AXIS_SOURCE_WHEEL);
    wl_pointer_send_axis_value120(server->pointer, WL_POINTER_AXIS_VERTICAL_SCROLL, steps120);
    wl_pointer_send_axis_value120(server->pointer, WL_POINTER_AXIS_VERTICAL_SCROLL, steps120);
    wl_pointer_send_frame(server->pointer);
    wl_display_flush_clients(server->display);
    pthread_mutex_unlock(&server->lock);
}

// A touch goes down, moves and lifts.
static inline void ServerTouchStroke(Server* server, int32_t id)
{
    pthread_mutex_lock(&server->lock);
    wl_touch_send_down(server->touch, ++server->serial, 1000, server->surface, id,
                       wl_fixed_from_int(1), wl_fixed_from_int(2));
    wl_touch_send_frame(server->touch);
    wl_touch_send_motion(server->touch, 1000, id, wl_fixed_from_int(3), wl_fixed_from_int(4));
    wl_touch_send_frame(server->touch);
    wl_touch_send_up(server->touch, ++server->serial, 1000, id);
    wl_touch_send_frame(server->touch);
    wl_display_flush_clients(server->display);
    pthread_mutex_unlock(&server->lock);
}

// Touches with the ids from 1 to count go down in one frame, then lift
// in another.
static inline void ServerTouchMany(Server* server, int32_t count)
{
    pthread_mutex_lock(&server->lock);
    for (int32_t id = 1; id <= count; id++)
    {
        wl_touch_send_down(server->touch, ++server->serial, 1000, server->surface, id,
                           wl_fixed_from_int(id), wl_fixed_from_int(id));
    }
    wl_touch_send_frame(server->touch);
    for (int32_t id = 1; id <= count; id++)
    {
        wl_touch_send_up(server->touch, ++server->serial, 1000, id);
    }
    wl_touch_send_frame(server->touch);
    wl_display_flush_clients(server->display);
    pthread_mutex_unlock(&server->lock);
}

// Relative motion: accelerated by half again, and the raw distance.
static inline void ServerRelativeMotion(Server* server, double dx, double dy)
{
    pthread_mutex_lock(&server->lock);
    zwp_relative_pointer_v1_send_relative_motion(
        server->relative, 0, 0, wl_fixed_from_double(dx * 1.5), wl_fixed_from_double(dy * 1.5),
        wl_fixed_from_double(dx), wl_fixed_from_double(dy));
    wl_pointer_send_frame(server->pointer);
    wl_display_flush_clients(server->display);
    pthread_mutex_unlock(&server->lock);
}

// What the client has asked for of the cursor so far.
static inline Cursor ServerCursor(Server* server)
{
    pthread_mutex_lock(&server->lock);
    Cursor cursor = server->cursor;
    pthread_mutex_unlock(&server->lock);
    return cursor;
}

// The seat's text input focuses on the last surface made.
static inline void ServerTextEnter(Server* server)
{
    pthread_mutex_lock(&server->lock);
    zwp_text_input_v3_send_enter(server->textInput, server->surface);
    wl_display_flush_clients(server->display);
    pthread_mutex_unlock(&server->lock);
}

// The seat's text input leaves the last surface made.
static inline void ServerTextLeave(Server* server)
{
    pthread_mutex_lock(&server->lock);
    zwp_text_input_v3_send_leave(server->textInput, server->surface);
    wl_display_flush_clients(server->display);
    pthread_mutex_unlock(&server->lock);
}

// The input method's next state: a composition with its cursor (NULL
// for none) and committed text (NULL for none), applied by done.
static inline void ServerCompose(Server* server, const char* preedit, int32_t begin, int32_t end,
                                 const char* commit)
{
    pthread_mutex_lock(&server->lock);
    if (commit != nullptr)
    {
        zwp_text_input_v3_send_commit_string(server->textInput, commit);
    }
    if (preedit != nullptr)
    {
        zwp_text_input_v3_send_preedit_string(server->textInput, preedit, begin, end);
    }
    zwp_text_input_v3_send_done(server->textInput, server->text.commits);
    wl_display_flush_clients(server->display);
    pthread_mutex_unlock(&server->lock);
}

static inline TextState ServerText(Server* server)
{
    pthread_mutex_lock(&server->lock);
    TextState text = server->text;
    pthread_mutex_unlock(&server->lock);
    return text;
}

static inline void ServerPointerLeave(Server* server)
{
    ServerPointerLeaveFrom(server, nullptr);
}

// Waits until a program that ended is gone from the compositor too, which
// reads what it sent until then, and forgets its windows: the next program
// starts with every surface, part and buffer to be kept still free. False
// when it is not gone in time.
static inline bool ServerForget(Server* server)
{
    for (int i = 0; i < 10000; i++)
    {
        pthread_mutex_lock(&server->lock);
        bool gone = wl_list_empty(wl_display_get_client_list(server->display)) != 0;
        if (gone)
        {
            memset(server->surfaces, 0, sizeof(server->surfaces));
            memset(server->parts, 0, sizeof(server->parts));
            memset(server->buffers, 0, sizeof(server->buffers));
            server->bufferCount = 0;
            server->shell = (Shell){0};
            server->configured = false;
        }
        pthread_mutex_unlock(&server->lock);
        if (gone)
        {
            return true;
        }
        struct timespec pause = {0, 500000};
        // hygiene: yields to the compositor's thread, at most five seconds in all
        (void)nanosleep(&pause, nullptr);
    }
    return false;
}

// Sends the window a configure. The caller holds the lock.
static inline void ServerSendConfigure(Server* server, int32_t width, int32_t height,
                                       const uint32_t* states, int count)
{
    struct wl_array array;
    wl_array_init(&array);
    for (int i = 0; i < count; i++)
    {
        *(uint32_t*)wl_array_add(&array, sizeof(uint32_t)) = states[i];
    }
    xdg_toplevel_send_configure(server->toplevel, width, height, &array);
    wl_array_release(&array);
    xdg_surface_send_configure(server->xdgSurface, ++server->serial);
    wl_display_flush_clients(server->display);
}

// Configures the toplevel again, as a compositor that resizes it or
// changes its states does: a size of 0 leaves it to the client.
static inline void ServerConfigure(Server* server, int32_t width, int32_t height,
                                   const uint32_t* states, int count)
{
    pthread_mutex_lock(&server->lock);
    ServerSendConfigure(server, width, height, states, count);
    pthread_mutex_unlock(&server->lock);
}

// The seat's devices change, as when a keyboard is unplugged.
static inline void ServerCapabilities(Server* server, uint32_t capabilities)
{
    pthread_mutex_lock(&server->lock);
    wl_seat_send_capabilities(server->seat, capabilities);
    wl_display_flush_clients(server->display);
    pthread_mutex_unlock(&server->lock);
}

// The seat goes, its global removed.
static inline void ServerRemoveSeat(Server* server)
{
    pthread_mutex_lock(&server->lock);
    wl_global_remove(server->seatGlobal);
    wl_display_flush_clients(server->display);
    pthread_mutex_unlock(&server->lock);
}

// The devices made and released so far, and the seats released.
static inline void ServerDevices(Server* server, int* madeOut, int* releasedOut, int* seatsOut)
{
    pthread_mutex_lock(&server->lock);
    *madeOut = server->devicesMade;
    *releasedOut = server->devicesReleased;
    *seatsOut = server->seatsReleased;
    pthread_mutex_unlock(&server->lock);
}

static inline Shell ServerShell(Server* server)
{
    pthread_mutex_lock(&server->lock);
    Shell shell = server->shell;
    pthread_mutex_unlock(&server->lock);
    return shell;
}

// What a surface was last given; all zero for a surface the server
// keeps nothing of.
static inline SurfaceState ServerSurfaceOf(Server* server, struct wl_resource* surface)
{
    pthread_mutex_lock(&server->lock);
    SurfaceState state = {0};
    for (int i = 0; i < SERVER_SURFACES && surface != nullptr; i++)
    {
        state = server->surfaces[i].surface == surface ? server->surfaces[i] : state;
    }
    pthread_mutex_unlock(&server->lock);
    return state;
}

// The surface of the subsurface made at an index, in the order made, or
// NULL.
static inline struct wl_resource* ServerPart(Server* server, int index)
{
    pthread_mutex_lock(&server->lock);
    struct wl_resource* surface =
        index >= 0 && index < server->shell.parts ? server->parts[index].surface : nullptr;
    pthread_mutex_unlock(&server->lock);
    return surface;
}

// Whether a buffer the client attached has been destroyed; false for
// one the server did not follow.
static inline bool ServerBufferGone(Server* server, const struct wl_resource* buffer)
{
    pthread_mutex_lock(&server->lock);
    bool gone = false;
    for (int i = 0; i < server->bufferCount; i++)
    {
        gone = server->buffers[i].buffer == buffer ? server->buffers[i].gone : gone;
    }
    pthread_mutex_unlock(&server->lock);
    return gone;
}

// The subsurface placed at a point relative to its parent, or NULL.
static inline struct wl_resource* ServerPartAt(Server* server, int32_t x, int32_t y)
{
    pthread_mutex_lock(&server->lock);
    struct wl_resource* found = nullptr;
    for (int i = 0; i < server->shell.parts; i++)
    {
        found =
            server->parts[i].x == x && server->parts[i].y == y ? server->parts[i].surface : found;
    }
    pthread_mutex_unlock(&server->lock);
    return found;
}

#endif // MAUL_WINDOW_TEST_WAYLAND_SERVER_H
