// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Modes of X11 windows, and showing and hiding them.

#include "x11_mode.h"

#include "allocator.h"
#include "core.h"
#include "monotonic.h"
#include "x11_chrome.h"
#include "x11_reply.h"

#include <string.h>

#define MODE_DEADLINE_NS 500000000u
// How long a window manager may take to take a window, or to let go of it.
#define WAIT_DEADLINE_NS 500000000u

// WM_HINTS: its flag for the state a window first shows in, the field of
// that state, and ICCCM's states.
enum
{
    hintState = 1 << 1,
    hintInitialState = 2,
    HINTS_FIELDS = 9,
    stateWithdrawn = 0,
    stateNormal = 1,
    stateIconic = 3,
};

// _NET_WM_STATE client message actions.
enum
{
    stateRemove = 0,
    stateAdd = 1,
};

static void PostMode(mwinX11Platform* platform, uint32_t slot, mwinWindowMode mode)
{
    mwinEvent event = {.kind = mwin_eventModeChanged, .timeNs = mwinMonotonicNow()};
    event.data.mode = mode;
    mwinPost(platform->context, slot, &event);
}

static void SetProperty(const mwinX11Platform* platform, xcb_window_t window, xcb_atom_t property,
                        xcb_atom_t type, uint32_t count, const void* data)
{
    platform->api.changeProperty(platform->connection, XCB_PROP_MODE_REPLACE, window, property,
                                 type, 32, count, data);
}

static void ChangeState(const mwinX11Platform* platform, xcb_window_t window, uint32_t action,
                        xcb_atom_t first, xcb_atom_t second)
{
    const uint32_t data[5] = {action, first, second, 1, 0};
    mwinX11SendToRoot(platform, window, platform->atoms[mwin_atomNetWmState], data);
}

// The _NET_WM_STATE atoms of a mode, before a window is mapped.
static uint32_t StateAtoms(const mwinX11Platform* platform, mwinWindowMode mode, bool above,
                           xcb_atom_t atoms[4])
{
    uint32_t count = 0;
    if (mode == mwin_modeBorderlessFullscreen)
    {
        atoms[count++] = platform->atoms[mwin_atomNetWmStateFullscreen];
    }
    if (mode == mwin_modeMaximized)
    {
        atoms[count++] = platform->atoms[mwin_atomNetWmStateMaximizedVert];
        atoms[count++] = platform->atoms[mwin_atomNetWmStateMaximizedHorz];
    }
    if (above)
    {
        atoms[count++] = platform->atoms[mwin_atomNetWmStateAbove];
    }
    return count;
}

// Writes the state a window manager reads as it maps the window: nobody
// but the program keeps the state of a withdrawn window.
void mwinX11SetStates(const mwinX11Platform* platform, const mwinX11Window* window,
                      mwinWindowStyle style)
{
    xcb_atom_t states[4];
    uint32_t count =
        StateAtoms(platform, window->hiddenMode, (style & mwin_styleAlwaysOnTop) != 0, states);
    SetProperty(platform, window->window, platform->atoms[mwin_atomNetWmState], XCB_ATOM_ATOM,
                count, states);
    uint32_t hints[HINTS_FIELDS] = {hintState};
    hints[hintInitialState] = window->hiddenMode == mwin_modeMinimized ? stateIconic : stateNormal;
    SetProperty(platform, window->window, XCB_ATOM_WM_HINTS, XCB_ATOM_WM_HINTS, HINTS_FIELDS,
                hints);
}

void mwinX11KeepAbove(const mwinX11Platform* platform, mwinX11Window* window, mwinWindowStyle style)
{
    if (window->withdrawn)
    {
        // Written as it shows, if the window manager still has it.
        if (!window->managed)
        {
            mwinX11SetStates(platform, window, style);
        }
        return;
    }
    if (window->unsettled)
    {
        window->aboveWaits = true;
        return;
    }
    ChangeState(platform, window->window,
                (style & mwin_styleAlwaysOnTop) != 0 ? stateAdd : stateRemove,
                platform->atoms[mwin_atomNetWmStateAbove], 0);
}

MWIN_NODISCARD static bool IsPopup(const mwinX11Platform* platform, uint32_t slot)
{
    return platform->context->windows[slot].def.kind != mwin_windowNormal;
}

// Moves a window onto a monitor, by its slot, for the window manager to
// make it fullscreen there: one fullscreen on another monitor leaves
// that state first, as a window manager keeps a fullscreen window where
// it is.
static void MoveToMonitor(mwinX11Platform* platform, mwinX11Window* window, int32_t monitor)
{
    if (monitor < 0 || window->monitor == monitor)
    {
        return;
    }
    if (platform->context->windows[window->slot].state.mode == mwin_modeBorderlessFullscreen)
    {
        ChangeState(platform, window->window, stateRemove,
                    platform->atoms[mwin_atomNetWmStateFullscreen], 0);
    }
    // Centered, so that the window manager finds it on that monitor.
    mwinPixelRect area = platform->context->monitors[monitor].info.bounds;
    int64_t x = (int64_t)area.x + ((int64_t)area.width - (int64_t)window->width) / 2;
    int64_t y = (int64_t)area.y + ((int64_t)area.height - (int64_t)window->height) / 2;
    const uint32_t place[2] = {(uint32_t)(int32_t)(x > area.x ? x : area.x),
                               (uint32_t)(int32_t)(y > area.y ? y : area.y)};
    platform->api.configureWindow(platform->connection, window->window,
                                  XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, place);
}

// Reports the mode a hidden window is to show in, when it changed.
static void KeepHiddenMode(mwinX11Platform* platform, const mwinX11Window* window)
{
    if (platform->context->windows[window->slot].state.mode != window->hiddenMode)
    {
        PostMode(platform, window->slot, window->hiddenMode);
    }
}

// Sends the window manager what asks for a mode.
static void Ask(const mwinX11Platform* platform, const mwinX11Window* window, mwinWindowMode mode)
{
    const xcb_atom_t* atoms = platform->atoms;
    if (mode == mwin_modeMinimized)
    {
        // ICCCM's IconicState.
        const uint32_t data[5] = {3, 0, 0, 0, 0};
        mwinX11SendToRoot(platform, window->window, atoms[mwin_atomWmChangeState], data);
    }
    else
    {
        bool fullscreen = mode == mwin_modeBorderlessFullscreen;
        bool maximized = mode == mwin_modeMaximized;
        if (platform->context->windows[window->slot].state.mode == mwin_modeMinimized)
        {
            // ICCCM's way back from IconicState.
            platform->api.mapWindow(platform->connection, window->window);
        }
        ChangeState(platform, window->window, fullscreen ? stateAdd : stateRemove,
                    atoms[mwin_atomNetWmStateFullscreen], 0);
        ChangeState(platform, window->window, maximized ? stateAdd : stateRemove,
                    atoms[mwin_atomNetWmStateMaximizedVert],
                    atoms[mwin_atomNetWmStateMaximizedHorz]);
    }
}

// Asks the window manager for a mode, and for borderless fullscreen on
// a monitor moves the window there first; _NET_WM_STATE answers.
int mwinX11RequestMode(mwinX11Platform* platform, mwinX11Window* window, uint32_t index,
                       mwinWindowMode mode, int32_t monitor)
{
    if (!platform->windowManager)
    {
        return mwin_outcomeUnsupported;
    }
    if (mode == mwin_modeBorderlessFullscreen)
    {
        MoveToMonitor(platform, window, monitor);
    }
    if (window->withdrawn)
    {
        // The window manager answers for no hidden window: it shows in the
        // mode the program gave it.
        window->hiddenMode = mode;
        KeepHiddenMode(platform, window);
        if (!window->managed)
        {
            mwinX11SetStates(platform, window,
                             platform->context->windows[window->slot].state.style);
        }
        return mwin_outcomeDone;
    }
    if (!window->unsettled)
    {
        // Else asked once the window manager took the window: some hear
        // nothing of one before.
        Ask(platform, window, mode);
    }
    window->modeRequest = (int32_t)index;
    window->modeDeadlineNs = mwinMonotonicNow() + MODE_DEADLINE_NS;
    return -1;
}

static void Map(mwinX11Platform* platform, mwinX11Window* window)
{
    if (!IsPopup(platform, window->slot))
    {
        mwinX11SetStates(platform, window, platform->context->windows[window->slot].state.style);
        window->managed = platform->windowManager;
    }
    window->withdrawn = false;
    window->unsettled = true;
    window->held = false;
    window->showWaits = false;
    window->aboveWaits = false;
    window->waitDeadlineNs = mwinMonotonicNow() + WAIT_DEADLINE_NS;
    platform->api.mapWindow(platform->connection, window->window);
}

void mwinX11Show(mwinX11Platform* platform, mwinX11Window* window)
{
    if (!window->withdrawn)
    {
        platform->api.mapWindow(platform->connection, window->window);
    }
    else if (window->managed)
    {
        // The window manager would take away the state written now with the
        // one it lets go of. It was told when the window was hidden.
        window->showWaits = true;
    }
    else
    {
        Map(platform, window);
    }
}

static void Unmap(mwinX11Platform* platform, mwinX11Window* window)
{
    window->hideWaits = false;
    window->unsettled = false;
    window->waitDeadlineNs = mwinMonotonicNow() + WAIT_DEADLINE_NS;
    platform->api.unmapWindow(platform->connection, window->window);
    if (IsPopup(platform, window->slot))
    {
        return;
    }
    // A minimized window is unmapped already, so ICCCM has the program tell
    // the window manager itself.
    union
    {
        xcb_unmap_notify_event_t unmap;
        char bytes[32];
    } event = {0};
    event.unmap.response_type = XCB_UNMAP_NOTIFY;
    event.unmap.event = platform->screen->root;
    event.unmap.window = window->window;
    platform->api.sendEvent(
        platform->connection, 0, platform->screen->root,
        XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY | XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT, event.bytes);
}

void mwinX11Hide(mwinX11Platform* platform, mwinX11Window* window)
{
    const mwinWindow* core = &platform->context->windows[window->slot];
    window->showWaits = false;
    if (window->withdrawn)
    {
        return;
    }
    window->withdrawn = true;
    window->hiddenMode = window->unsettled ? window->hiddenMode : core->state.mode;
    if (window->modeRequest >= 0)
    {
        uint32_t request = (uint32_t)window->modeRequest;
        window->modeRequest = -1;
        window->hiddenMode = core->requests[request].value.mode.kind;
        KeepHiddenMode(platform, window);
        mwinComplete(platform->context, window->slot, request, mwin_outcomeDone);
    }
    KeepHiddenMode(platform, window);
    if (window->managed && window->unsettled)
    {
        // The window manager would map the window after all, as it comes to
        // the request to map it.
        window->hideWaits = true;
        window->waitDeadlineNs = mwinMonotonicNow() + WAIT_DEADLINE_NS;
        return;
    }
    Unmap(platform, window);
}

// The mode _NET_WM_STATE gives a window.
static mwinWindowMode ReadMode(const mwinX11Platform* platform, const mwinX11Window* window)
{
    const mwinX11Api* api = &platform->api;
    const xcb_atom_t* atoms = platform->atoms;
    xcb_get_property_reply_t* reply = mwinX11CheckProperty(
        api,
        api->getPropertyReply(platform->connection,
                              api->getProperty(platform->connection, 0, window->window,
                                               atoms[mwin_atomNetWmState], XCB_ATOM_ATOM, 0, 64),
                              nullptr));
    if (reply == nullptr)
    {
        return mwin_modeWindowed;
    }
    const xcb_atom_t* states = api->getPropertyValue(reply);
    size_t count = mwinX11PropertyBytes(reply) / sizeof(xcb_atom_t);
    bool fullscreen = false;
    bool hidden = false;
    int maximized = 0;
    for (size_t i = 0; i < count; i++)
    {
        fullscreen |= states[i] == atoms[mwin_atomNetWmStateFullscreen];
        hidden |= states[i] == atoms[mwin_atomNetWmStateHidden];
        maximized += states[i] == atoms[mwin_atomNetWmStateMaximizedVert] ||
                     states[i] == atoms[mwin_atomNetWmStateMaximizedHorz];
    }
    mwinReleaseSystemMemory(reply);
    return hidden ? mwin_modeMinimized
                  : (fullscreen ? mwin_modeBorderlessFullscreen
                                : (maximized == 2 ? mwin_modeMaximized : mwin_modeWindowed));
}

void mwinX11OnState(mwinX11Platform* platform, uint32_t slot)
{
    mwinX11Window* window = &platform->windows[slot];
    if (window->withdrawn || window->unsettled)
    {
        // The program's own writing, or a window manager at work on it as it
        // takes the window or lets go.
        return;
    }
    mwinWindow* core = &platform->context->windows[slot];
    mwinWindowMode mode = ReadMode(platform, window);
    if (mode != core->state.mode)
    {
        PostMode(platform, slot, mode);
    }
    if (window->modeRequest >= 0 && core->requests[window->modeRequest].value.mode.kind == mode)
    {
        mwinComplete(platform->context, slot, (uint32_t)window->modeRequest, mwin_outcomeDone);
        window->modeRequest = -1;
    }
}

// The window manager has the window, or there is none: what was asked
// meanwhile is asked now.
static void Settle(mwinX11Platform* platform, uint32_t slot)
{
    mwinX11Window* window = &platform->windows[slot];
    window->unsettled = false;
    const mwinWindow* core = &platform->context->windows[slot];
    if (window->aboveWaits)
    {
        window->aboveWaits = false;
        mwinX11KeepAbove(platform, window, core->state.style);
    }
    if (window->modeRequest >= 0)
    {
        // Before the state is read, which may answer the request by chance.
        Ask(platform, window, core->requests[window->modeRequest].value.mode.kind);
        window->modeDeadlineNs = mwinMonotonicNow() + MODE_DEADLINE_NS;
    }
    mwinX11OnState(platform, slot);
}

void mwinX11OnMapped(mwinX11Platform* platform, uint32_t slot)
{
    const mwinX11Window* window = &platform->windows[slot];
    if (window->unsettled && !window->withdrawn && (window->held || !window->managed))
    {
        Settle(platform, slot);
    }
}

void mwinX11OnManaged(mwinX11Platform* platform, uint32_t slot)
{
    mwinX11Window* window = &platform->windows[slot];
    const mwinX11Api* api = &platform->api;
    xcb_atom_t atom = platform->atoms[mwin_atomWmState];
    xcb_get_property_reply_t* reply = mwinX11CheckProperty(
        api,
        api->getPropertyReply(
            platform->connection,
            api->getProperty(platform->connection, 0, window->window, atom, atom, 0, 2), nullptr));
    uint32_t state = stateWithdrawn;
    if (reply != nullptr && mwinX11PropertyBytes(reply) >= sizeof(state))
    {
        memcpy(&state, api->getPropertyValue(reply), sizeof(state));
    }
    mwinReleaseSystemMemory(reply);
    if (state != stateWithdrawn)
    {
        window->managed = true;
        window->held = true;
        if (window->hideWaits)
        {
            Unmap(platform, window);
        }
        // One it is to show it maps last, and may hear nothing before.
        bool shown = state == stateIconic || platform->context->windows[slot].state.visible;
        if (window->unsettled && !window->withdrawn && shown)
        {
            Settle(platform, slot);
        }
    }
    else if (window->withdrawn && !window->hideWaits)
    {
        window->managed = false;
        if (window->showWaits)
        {
            Map(platform, window);
        }
    }
}

void mwinX11CheckDeadlines(mwinX11Platform* platform, uint64_t now)
{
    for (uint32_t i = 0; i < platform->context->limits.windows; i++)
    {
        mwinX11Window* window = &platform->windows[i];
        bool late = now >= window->waitDeadlineNs;
        if (window->hideWaits && late)
        {
            Unmap(platform, window);
        }
        else if (window->showWaits && late)
        {
            Map(platform, window);
        }
        else if (window->unsettled && !window->withdrawn && late)
        {
            Settle(platform, i);
        }
        if (window->modeRequest >= 0 && now >= window->modeDeadlineNs)
        {
            // A request back to the mode the window never left is done.
            const mwinWindow* core = &platform->context->windows[i];
            bool given = core->state.mode == core->requests[window->modeRequest].value.mode.kind;
            mwinComplete(platform->context, i, (uint32_t)window->modeRequest,
                         given ? mwin_outcomeDone : mwin_outcomeDenied);
            window->modeRequest = -1;
        }
    }
}
