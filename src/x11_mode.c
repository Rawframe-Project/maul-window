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

// How long a window manager may take to show a mode, to take a window or to
// let go of it, from when it was sent the request.
#define DEADLINE_NS 500000000u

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

// The check window a window names, 0 for none.
static xcb_window_t CheckWindow(const mwinX11Platform* platform, xcb_window_t window)
{
    const mwinX11Api* api = &platform->api;
    xcb_get_property_reply_t* reply = mwinX11CheckProperty(
        api, api->getPropertyReply(platform->connection,
                                   api->getProperty(platform->connection, 0, window,
                                                    platform->atoms[mwin_atomNetSupportingWmCheck],
                                                    XCB_ATOM_WINDOW, 0, 1),
                                   nullptr));
    xcb_window_t check = 0;
    if (reply != nullptr && mwinX11PropertyBytes(reply) == sizeof(check))
    {
        memcpy(&check, api->getPropertyValue(reply), sizeof(check));
    }
    mwinReleaseSystemMemory(reply);
    return check;
}

void mwinX11FindManager(mwinX11Platform* platform)
{
    xcb_window_t check = CheckWindow(platform, platform->screen->root);
    platform->windowManager = check != 0 && CheckWindow(platform, check) == check;
}

MWIN_NODISCARD static bool IsPopup(const mwinX11Platform* platform, uint32_t slot)
{
    return platform->context->windows[slot].def.kind != mwin_windowNormal;
}

// Whether a window manager is at work on the window, taking it or letting
// go of it: what is asked meanwhile may be lost.
MWIN_NODISCARD static bool IsBetween(const mwinX11Window* window)
{
    return window->managed && (window->withdrawn || window->unsettled);
}

void mwinX11Configure(const mwinX11Platform* platform, mwinX11Window* window, uint16_t mask,
                      const uint32_t* values)
{
    if (!IsBetween(window))
    {
        platform->api.configureWindow(platform->connection, window->window, mask, values);
        return;
    }
    for (uint32_t i = 0; i < 4; i++)
    {
        // X, Y, WIDTH and HEIGHT are the mask's lowest four bits.
        if ((mask & (1u << i)) != 0)
        {
            window->configure[i] = *values++;
        }
    }
    window->configureWaits |= mask;
}

// Places and sizes the window as was asked while a window manager was at
// work on it.
static void ConfigureWaiting(const mwinX11Platform* platform, mwinX11Window* window)
{
    uint32_t values[4];
    uint32_t count = 0;
    for (uint32_t i = 0; i < 4; i++)
    {
        if ((window->configureWaits & (1u << i)) != 0)
        {
            values[count++] = window->configure[i];
        }
    }
    if (count > 0)
    {
        platform->api.configureWindow(platform->connection, window->window, window->configureWaits,
                                      values);
    }
    window->configureWaits = 0;
}

void mwinX11KeepAbove(const mwinX11Platform* platform, mwinX11Window* window, mwinWindowStyle style)
{
    // A hidden window has it written as it shows.
    if (window->withdrawn || window->unsettled)
    {
        window->aboveWaits = !window->withdrawn;
        return;
    }
    ChangeState(platform, window->window,
                (style & mwin_styleAlwaysOnTop) != 0 ? stateAdd : stateRemove,
                platform->atoms[mwin_atomNetWmStateAbove], 0);
}

// Moves a window onto a monitor, by its slot, for the window manager to
// make it fullscreen there: one fullscreen on another monitor leaves
// that state first, as a window manager keeps a fullscreen window where
// it is.
static void MoveToMonitor(const mwinX11Platform* platform, mwinX11Window* window, int32_t monitor)
{
    const mwinContext* context = platform->context;
    if (monitor < 0 || window->monitor == monitor ||
        context->monitors[monitor].status != mwin_slotLive)
    {
        return;
    }
    if (!window->withdrawn &&
        context->windows[window->slot].state.mode == mwin_modeBorderlessFullscreen)
    {
        ChangeState(platform, window->window, stateRemove,
                    platform->atoms[mwin_atomNetWmStateFullscreen], 0);
    }
    // Centered, so that the window manager finds it on that monitor.
    mwinPixelRect area = context->monitors[monitor].info.bounds;
    int64_t x = (int64_t)area.x + ((int64_t)area.width - (int64_t)window->width) / 2;
    int64_t y = (int64_t)area.y + ((int64_t)area.height - (int64_t)window->height) / 2;
    const uint32_t place[2] = {(uint32_t)(int32_t)(x > area.x ? x : area.x),
                               (uint32_t)(int32_t)(y > area.y ? y : area.y)};
    mwinX11Configure(platform, window, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, place);
}

// Reports the window's mode, when it changed.
static void KeepMode(mwinX11Platform* platform, const mwinX11Window* window, mwinWindowMode mode)
{
    if (platform->context->windows[window->slot].state.mode != mode)
    {
        PostMode(platform, window->slot, mode);
    }
}

// Asks the window manager for a mode; _NET_WM_STATE answers.
static void Ask(const mwinX11Platform* platform, mwinX11Window* window, mwinWindowMode mode)
{
    const xcb_atom_t* atoms = platform->atoms;
    window->askedMode = (int32_t)mode;
    window->modeDeadlineNs = 0;
    if (mode == mwin_modeMinimized)
    {
        // ICCCM's IconicState.
        const uint32_t data[5] = {stateIconic, 0, 0, 0, 0};
        mwinX11SendToRoot(platform, window->window, atoms[mwin_atomWmChangeState], data);
        return;
    }
    bool fullscreen = mode == mwin_modeBorderlessFullscreen;
    bool maximized = mode == mwin_modeMaximized;
    if (fullscreen)
    {
        MoveToMonitor(platform, window, window->modeMonitor);
    }
    ChangeState(platform, window->window, fullscreen ? stateAdd : stateRemove,
                atoms[mwin_atomNetWmStateFullscreen], 0);
    ChangeState(platform, window->window, maximized ? stateAdd : stateRemove,
                atoms[mwin_atomNetWmStateMaximizedVert], atoms[mwin_atomNetWmStateMaximizedHorz]);
}

// Brings a minimized window back to show in a mode, ICCCM's way from
// IconicState: the window manager takes it anew.
static void Raise(const mwinX11Platform* platform, mwinX11Window* window, mwinWindowMode mode)
{
    window->unsettled = true;
    window->held = false;
    window->hiddenMode = mode;
    window->waitDeadlineNs = 0;
    platform->api.mapWindow(platform->connection, window->window);
}

// Goes on with the mode asked for last, once the window manager showed the
// one it was asked for or is late with it: done, denied, or asked for now.
static void AskNext(mwinX11Platform* platform, mwinX11Window* window, bool late)
{
    const mwinWindow* core = &platform->context->windows[window->slot];
    mwinWindowMode mode = core->state.mode;
    int32_t asked = window->askedMode;
    // Minimized is so once WM_STATE says it too: before, a window manager is
    // still at it, and would minimize the window whatever it is asked.
    bool shown = (int32_t)mode == asked && (mode != mwin_modeMinimized || window->iconic);
    if (asked >= 0 && !late && !shown)
    {
        return;
    }
    window->askedMode = -1;
    if (window->modeRequest < 0)
    {
        return;
    }
    uint32_t request = (uint32_t)window->modeRequest;
    mwinWindowMode wanted = core->requests[request].value.mode.kind;
    bool there = (int32_t)wanted == asked || window->modeMonitor < 0 ||
                 window->modeMonitor == window->monitor;
    bool done = mode == wanted && there;
    bool over = done || (late && (int32_t)wanted == asked);
    if (!over && window->iconic && mode == mwin_modeMinimized)
    {
        Raise(platform, window, wanted);
        return;
    }
    if (!over)
    {
        Ask(platform, window, wanted);
        return;
    }
    window->modeRequest = -1;
    mwinComplete(platform->context, window->slot, request,
                 done ? mwin_outcomeDone : mwin_outcomeDenied);
}

int mwinX11RequestMode(mwinX11Platform* platform, mwinX11Window* window, uint32_t index,
                       mwinWindowMode mode, int32_t monitor)
{
    if (!platform->windowManager)
    {
        return mwin_outcomeUnsupported;
    }
    if (window->withdrawn)
    {
        // The window manager answers for no hidden window: it shows in the
        // mode the program gave it.
        window->hiddenMode = mode;
        MoveToMonitor(platform, window, monitor);
        KeepMode(platform, window, mode);
        return mwin_outcomeDone;
    }
    window->modeRequest = (int32_t)index;
    window->modeMonitor = monitor;
    if (!window->unsettled && window->askedMode < 0)
    {
        AskNext(platform, window, false);
    }
    return -1;
}

static void Map(mwinX11Platform* platform, mwinX11Window* window)
{
    if (!IsPopup(platform, window->slot))
    {
        mwinX11SetStates(platform, window, platform->context->windows[window->slot].state.style);
        window->managed = platform->windowManager;
    }
    if (window->restoresSize)
    {
        // One as large as the screen is maximized by some window managers.
        const uint32_t size[2] = {window->ownWidth, window->ownHeight};
        platform->api.configureWindow(platform->connection, window->window,
                                      XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, size);
        window->restoresSize = false;
    }
    ConfigureWaiting(platform, window);
    window->withdrawn = false;
    window->unsettled = true;
    window->held = false;
    window->iconic = false;
    window->showWaits = false;
    window->aboveWaits = false;
    window->waitDeadlineNs = 0;
    platform->api.mapWindow(platform->connection, window->window);
}

void mwinX11Show(mwinX11Platform* platform, mwinX11Window* window)
{
    if (window->withdrawn && window->managed)
    {
        // The window manager would take away the state written now with the
        // one it lets go of.
        window->showWaits = true;
    }
    else if (window->withdrawn)
    {
        Map(platform, window);
    }
}

static void Unmap(mwinX11Platform* platform, mwinX11Window* window)
{
    window->hideWaits = false;
    window->unsettled = false;
    window->waitDeadlineNs = 0;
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
    if (!window->unsettled)
    {
        window->hiddenMode =
            window->askedMode >= 0 ? (mwinWindowMode)window->askedMode : core->state.mode;
    }
    window->restoresSize = window->unsettled || core->state.mode != mwin_modeWindowed;
    window->withdrawn = true;
    window->askedMode = -1;
    int32_t request = window->modeRequest;
    if (request >= 0)
    {
        window->modeRequest = -1;
        window->hiddenMode = core->requests[request].value.mode.kind;
        MoveToMonitor(platform, window, window->modeMonitor);
    }
    KeepMode(platform, window, window->hiddenMode);
    if (request >= 0)
    {
        mwinComplete(platform->context, window->slot, (uint32_t)request, mwin_outcomeDone);
    }
    if (window->managed && window->unsettled)
    {
        // The window manager would map the window after all, as it comes to
        // the request to map it.
        window->hideWaits = true;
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
    KeepMode(platform, window, ReadMode(platform, window));
    AskNext(platform, window, false);
}

// The window manager has the window, or there is none: what was asked
// meanwhile is asked now.
static void Settle(mwinX11Platform* platform, mwinX11Window* window)
{
    window->unsettled = false;
    // WM_STATE may say minimized before _NET_WM_STATE does.
    bool minimized = window->iconic && window->hiddenMode == mwin_modeMinimized;
    KeepMode(platform, window, minimized ? mwin_modeMinimized : ReadMode(platform, window));
    ConfigureWaiting(platform, window);
    if (window->aboveWaits)
    {
        window->aboveWaits = false;
        mwinX11KeepAbove(platform, window, platform->context->windows[window->slot].state.style);
    }
    AskNext(platform, window, false);
}

// Goes on once the window manager has the window and has mapped it, or keeps
// it minimized: mapping is the last it does as it takes one, and what it is
// asked before may be lost.
static void Take(mwinX11Platform* platform, mwinX11Window* window)
{
    bool mapped = platform->context->windows[window->slot].state.visible;
    if (!window->unsettled || (window->managed && !window->held) || (!mapped && !window->iconic))
    {
        return;
    }
    if (window->hideWaits)
    {
        Unmap(platform, window);
    }
    else if (!window->withdrawn)
    {
        Settle(platform, window);
    }
}

void mwinX11OnMapped(mwinX11Platform* platform, uint32_t slot)
{
    Take(platform, &platform->windows[slot]);
}

// The window manager let go of a window the program hides.
static void Release(mwinX11Platform* platform, mwinX11Window* window)
{
    window->managed = false;
    if (window->showWaits)
    {
        Map(platform, window);
    }
    else
    {
        ConfigureWaiting(platform, window);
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
    window->iconic = state == stateIconic;
    if (state == stateWithdrawn)
    {
        if (window->withdrawn && window->managed && !window->hideWaits)
        {
            Release(platform, window);
        }
        return;
    }
    window->managed = true;
    window->held = true;
    Take(platform, window);
    if (!window->unsettled && !window->withdrawn)
    {
        AskNext(platform, window, false);
    }
}

void mwinX11StartDeadlines(mwinX11Platform* platform, uint64_t now)
{
    for (uint32_t i = 0; i < platform->context->limits.windows; i++)
    {
        mwinX11Window* window = &platform->windows[i];
        window->waitDeadlineNs =
            window->waitDeadlineNs == 0 ? now + DEADLINE_NS : window->waitDeadlineNs;
        window->modeDeadlineNs =
            window->modeDeadlineNs == 0 ? now + DEADLINE_NS : window->modeDeadlineNs;
    }
}

// Whether a deadline that was started is over.
MWIN_NODISCARD static bool IsLate(uint64_t deadlineNs, uint64_t now)
{
    return deadlineNs != 0 && now >= deadlineNs;
}

void mwinX11CheckDeadlines(mwinX11Platform* platform, uint64_t now)
{
    for (uint32_t i = 0; i < platform->context->limits.windows; i++)
    {
        mwinX11Window* window = &platform->windows[i];
        if (window->window == 0)
        {
            continue;
        }
        if (IsBetween(window) && IsLate(window->waitDeadlineNs, now))
        {
            // It may have quit, and no later window is to wait for it.
            mwinX11FindManager(platform);
            if (window->hideWaits)
            {
                Unmap(platform, window);
            }
            else if (window->withdrawn)
            {
                Release(platform, window);
            }
            else if (window->iconic && window->hiddenMode != mwin_modeMinimized)
            {
                // It was not brought back.
                window->unsettled = false;
                window->askedMode = (int32_t)window->hiddenMode;
                AskNext(platform, window, true);
            }
            else
            {
                Settle(platform, window);
            }
        }
        if (window->askedMode >= 0 && IsLate(window->modeDeadlineNs, now))
        {
            AskNext(platform, window, true);
        }
    }
}
