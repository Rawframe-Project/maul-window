// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Modes of X11 windows, and showing and hiding them.

#include "x11_mode.h"

#include "allocator.h"
#include "core.h"
#include "monotonic.h"
#include "x11_ask.h"
#include "x11_chrome.h"
#include "x11_found.h"
#include "x11_place.h"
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
void mwinX11SetStates(const mwinX11Platform* platform, const mwinX11Window* window)
{
    xcb_atom_t states[4];
    uint32_t count = StateAtoms(platform, window->hiddenMode, window->above, states);
    SetProperty(platform, window->window, platform->atoms[mwin_atomNetWmState], XCB_ATOM_ATOM,
                count, states);
    uint32_t hints[HINTS_FIELDS] = {hintState};
    hints[hintInitialState] = window->hiddenMode == mwin_modeMinimized ? stateIconic : stateNormal;
    SetProperty(platform, window->window, XCB_ATOM_WM_HINTS, XCB_ATOM_WM_HINTS, HINTS_FIELDS,
                hints);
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

// Whether what is asked now is heard, or waits.
MWIN_NODISCARD static bool IsHeard(const mwinX11Window* window, mwinX11Ask ask)
{
    switch (ask)
    {
    case mwin_x11AskHide:
        // The window manager would map the window after all, as it comes to
        // the request to map it.
        return !window->managed || !window->unsettled;
    case mwin_x11AskShow:
        // The window manager would take away the state written now with the
        // one it lets go of.
        return !window->managed;
    case mwin_x11AskPlace:
    case mwin_x11AskSize:
        // The X server places a window that no window manager holds.
        return !IsBetween(window);
    case mwin_x11AskAbove:
        return !window->withdrawn && !window->unsettled;
    case mwin_x11AskMode:
        // Mutter forgets a mode as it puts the window into a frame; and on the
        // way to be maximized beneath full screen it has others for a moment.
        return !window->withdrawn && !window->unsettled && window->frameUntilNs == 0 &&
               window->refillsUntilNs == 0;
    case mwin_x11AskFocus:
        // Minimized after it, the window would come back.
        return !window->withdrawn && !window->unsettled && window->askedMode < 0 &&
               window->modeRequest < 0;
    case mwin_x11AskCount:
        break;
    }
    return false;
}

static void Wait(mwinX11Window* window, mwinX11Ask ask)
{
    window->waits |= 1u << ask;
}

// Forgets what waits.
static void Drop(mwinX11Window* window, mwinX11Ask ask)
{
    window->waits &= ~(1u << ask);
}

MWIN_NODISCARD static bool Waits(const mwinX11Window* window, mwinX11Ask ask)
{
    return (window->waits & (1u << ask)) != 0;
}

static void Place(const mwinX11Platform* platform, const mwinX11Window* window)
{
    platform->api.configureWindow(platform->connection, window->window,
                                  XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, window->askedPlace);
}

// Chooses the place that puts a window onto a monitor, by its slot, for the
// window manager to make it fullscreen there: one fullscreen on another
// monitor leaves that state first, as a window manager keeps a fullscreen
// window where it is. False when it is there.
MWIN_NODISCARD static bool ChoosePlaceOn(const mwinX11Platform* platform, mwinX11Window* window,
                                         int32_t monitor)
{
    const mwinContext* context = platform->context;
    if (monitor < 0 || window->monitor == monitor ||
        context->monitors[monitor].status != mwin_slotLive)
    {
        return false;
    }
    if (!window->withdrawn &&
        context->windows[window->slot].state.mode == mwin_modeBorderlessFullscreen)
    {
        ChangeState(platform, window->window, stateRemove,
                    platform->atoms[mwin_atomNetWmStateFullscreen], 0);
    }
    // Centered, so that the window manager finds it on that monitor.
    const uint32_t size[2] = {window->width, window->height};
    mwinX11CenterOn(platform, monitor, size, window->askedPlace);
    return true;
}

// Reports whether the window shows, when that changed. One that was hidden
// before it came to show never does, whatever maps it meanwhile.
static void KeepVisible(mwinX11Platform* platform, const mwinX11Window* window)
{
    const mwinWindowState* state = &platform->context->windows[window->slot].state;
    bool shows = window->mapped && state->mode != mwin_modeMinimized &&
                 (state->visible || !window->withdrawn);
    if (state->visible != shows)
    {
        mwinEvent event = {.kind = shows ? mwin_eventShown : mwin_eventHidden,
                           .timeNs = mwinMonotonicNow()};
        mwinPost(platform->context, window->slot, &event);
    }
}

// Reports the window's mode, when it changed.
static void KeepMode(mwinX11Platform* platform, const mwinX11Window* window, mwinWindowMode mode)
{
    if (platform->context->windows[window->slot].state.mode != mode)
    {
        PostMode(platform, window->slot, mode);
        KeepVisible(platform, window);
    }
}

// Sends the window manager a request for a mode.
static void SendMode(const mwinX11Platform* platform, mwinX11Window* window, mwinWindowMode mode)
{
    const xcb_atom_t* atoms = platform->atoms;
    if (mode == mwin_modeMinimized)
    {
        // ICCCM's IconicState.
        const uint32_t data[5] = {stateIconic, 0, 0, 0, 0};
        mwinX11SendToRoot(platform, window->window, atoms[mwin_atomWmChangeState], data);
        return;
    }
    bool fullscreen = mode == mwin_modeBorderlessFullscreen;
    bool maximized = mode == mwin_modeMaximized;
    if (fullscreen && ChoosePlaceOn(platform, window, window->modeMonitor))
    {
        Place(platform, window);
    }
    ChangeState(platform, window->window, fullscreen ? stateAdd : stateRemove,
                atoms[mwin_atomNetWmStateFullscreen], 0);
    if (fullscreen)
    {
        // One that is maximized stays so beneath: Mutter would give it its
        // windowed size, and leave it that small in full screen.
        return;
    }
    ChangeState(platform, window->window, maximized ? stateAdd : stateRemove,
                atoms[mwin_atomNetWmStateMaximizedVert], atoms[mwin_atomNetWmStateMaximizedHorz]);
}

// Asks the window manager for a mode; _NET_WM_STATE answers.
static void Ask(const mwinX11Platform* platform, mwinX11Window* window, mwinWindowMode mode)
{
    window->askedMode = (int32_t)mode;
    window->modeDeadlineNs = 0;
    window->leaving = false;
    SendMode(platform, window, mode);
}

// Waits for a minimized window that was asked to come back in a mode: the
// window manager takes it anew.
static void AwaitBack(mwinX11Window* window, mwinWindowMode mode)
{
    window->unsettled = true;
    window->held = false;
    window->hiddenMode = mode;
    window->waitDeadlineNs = 0;
}

// Brings a minimized window back to show in a mode, ICCCM's way from
// IconicState, or EWMH's where it is mapped still; the mode request waits for
// that.
static void Raise(const mwinX11Platform* platform, mwinX11Window* window, mwinWindowMode mode)
{
    AwaitBack(window, mode);
    Wait(window, mwin_x11AskMode);
    if (window->mapped)
    {
        // The X server would say nothing of it to the window manager.
        const uint32_t data[5] = {1, XCB_CURRENT_TIME, 0, 0, 0};
        mwinX11SendToRoot(platform, window->window, platform->atoms[mwin_atomNetActiveWindow],
                          data);
        return;
    }
    platform->api.mapWindow(platform->connection, window->window);
}

// Whether the window manager may have yet to read a request to minimize the
// window that was answered already.
MWIN_NODISCARD static bool IsMinimizeSent(const mwinX11Window* window)
{
    return mwinMonotonicNow() < window->minimizesUntilNs;
}

// Whether a window that is not said to be minimized may be about to: it is
// unmapped, for that or as it is on another desktop, which some window
// managers unmap it for; or one was asked to minimize it before.
MWIN_NODISCARD static bool MayBeMinimizing(const mwinX11Platform* platform,
                                           const mwinX11Window* window)
{
    const mwinWindowState* state = &platform->context->windows[window->slot].state;
    return state->mode != mwin_modeMinimized && (!window->mapped || IsMinimizeSent(window));
}

// Asks for a mode the window has as far as is known: the user may have given
// it another since, and the window manager says nothing to one it has.
static void AskAnew(const mwinX11Platform* platform, mwinX11Window* window, mwinWindowMode mode)
{
    SendMode(platform, window, mode);
    if (mode == mwin_modeMinimized)
    {
        window->minimizesUntilNs = mwinMonotonicNow() + DEADLINE_NS;
        return;
    }
    // Nothing to one that is mapped, and one minimized since comes back.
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
    bool halfway = MayBeMinimizing(platform, window);
    if (window->leaving && mode == mwin_modeMinimized && window->iconic)
    {
        // It was to be minimized before it was asked for: it is to come back.
        asked = -1;
        window->minimizesUntilNs = 0;
    }
    else if (asked >= 0 && !late && (!shown || (window->leaving && halfway)))
    {
        return;
    }
    window->askedMode = -1;
    window->leaving = false;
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
        window->leaving = wanted != mwin_modeMinimized && IsMinimizeSent(window);
        return;
    }
    if (done && (int32_t)wanted != asked)
    {
        if (halfway && !late)
        {
            Ask(platform, window, wanted);
            window->leaving = true;
            return;
        }
        AskAnew(platform, window, wanted);
    }
    window->modeRequest = -1;
    mwinComplete(platform->context, window->slot, request,
                 done ? mwin_outcomeDone : mwin_outcomeDenied);
}

// Whether the window is shown or hidden as asked: a shown one is mapped, or
// kept minimized, and no wait is left.
MWIN_NODISCARD static bool IsAsAsked(const mwinX11Window* window, bool visible)
{
    if (window->mapping || window->unmapping || window->unsettled)
    {
        return false;
    }
    return visible ? !window->withdrawn && (window->mapped || window->iconic)
                   : window->withdrawn && !window->mapped && !Waits(window, mwin_x11AskHide);
}

// Answers the request to show or hide the window once it is so, or denies it
// when the window manager is late with it.
static void AnswerVisible(const mwinX11Platform* platform, mwinX11Window* window, bool late)
{
    if (window->window == 0 || window->visibleRequest < 0)
    {
        return;
    }
    uint32_t request = (uint32_t)window->visibleRequest;
    const mwinWindow* core = &platform->context->windows[window->slot];
    bool done = IsAsAsked(window, core->requests[request].value.visible);
    if (done || late)
    {
        window->visibleRequest = -1;
        mwinComplete(platform->context, window->slot, request,
                     done ? mwin_outcomeDone : mwin_outcomeDenied);
    }
}

int mwinX11RequestVisible(mwinX11Platform* platform, mwinX11Window* window, uint32_t index)
{
    const mwinWindow* core = &platform->context->windows[window->slot];
    bool done = IsAsAsked(window, core->requests[index].value.visible);
    window->visibleRequest = done ? -1 : (int32_t)index;
    window->visibleDeadlineNs = 0;
    return done ? mwin_outcomeDone : -1;
}

static void Map(mwinX11Platform* platform, mwinX11Window* window)
{
    if (!IsPopup(platform, window->slot))
    {
        mwinX11SetStates(platform, window);
        window->managed = platform->windowManager;
    }
    if (mwinX11TakesOwnPlace(platform, window))
    {
        platform->api.configureWindow(platform->connection, window->window,
                                      XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, window->ownPlace);
    }
    if (mwinX11TakesOwnSize(platform, window))
    {
        // One as large as the screen is maximized by some window managers.
        const uint32_t size[2] = {window->ownWidth, window->ownHeight};
        platform->api.configureWindow(platform->connection, window->window,
                                      XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, size);
    }
    window->withdrawn = false;
    window->unsettled = true;
    window->held = false;
    window->iconic = false;
    window->mapping = true;
    window->waitDeadlineNs = 0;
    window->visibleDeadlineNs = 0;
    platform->api.mapWindow(platform->connection, window->window);
}

// Tells the window manager that the program took a window away.
static void TellWithdrawn(const mwinX11Platform* platform, const mwinX11Window* window)
{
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

static void Unmap(mwinX11Platform* platform, mwinX11Window* window)
{
    window->unsettled = false;
    window->unmapping = window->mapping || window->mapped;
    window->visibleDeadlineNs = 0;
    window->waitDeadlineNs = 0;
    platform->api.unmapWindow(platform->connection, window->window);
    if (IsPopup(platform, window->slot))
    {
        return;
    }
    TellWithdrawn(platform, window);
}

// The mode _NET_WM_STATE gives a window, or beneath minimized the one it is
// to come back in.
static mwinWindowMode ReadMode(const mwinX11Platform* platform, mwinX11Window* window, bool beneath)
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
    window->maximized = maximized == 2;
    return hidden && !beneath
               ? mwin_modeMinimized
               : (fullscreen ? mwin_modeBorderlessFullscreen
                             : (maximized == 2 ? mwin_modeMaximized : mwin_modeWindowed));
}

// Focus through the window manager, or directly without one or for a popup,
// which the window manager does not see.
static void Focus(const mwinX11Platform* platform, mwinX11Window* window)
{
    if (platform->windowManager && !IsPopup(platform, window->slot))
    {
        if (platform->context->windows[window->slot].state.mode == mwin_modeMinimized)
        {
            // EWMH has it brought back. One that may have lost maximized is to
            // have it again.
            mwinWindowMode mode = ReadMode(platform, window, true);
            bool lost = mode == mwin_modeWindowed && window->maximizesUntilNs != 0;
            AwaitBack(window, lost ? mwin_modeMaximized : mode);
        }
        const uint32_t data[5] = {1, XCB_CURRENT_TIME, 0, 0, 0};
        mwinX11SendToRoot(platform, window->window, platform->atoms[mwin_atomNetActiveWindow],
                          data);
        return;
    }
    platform->api.setInputFocus(platform->connection, XCB_INPUT_FOCUS_POINTER_ROOT, window->window,
                                XCB_CURRENT_TIME);
}

static void Send(mwinX11Platform* platform, mwinX11Window* window, mwinX11Ask ask)
{
    switch (ask)
    {
    case mwin_x11AskHide:
        Unmap(platform, window);
        break;
    case mwin_x11AskPlace:
        Place(platform, window);
        window->placeUntilNs = mwinMonotonicNow() + DEADLINE_NS;
        break;
    case mwin_x11AskSize:
        platform->api.configureWindow(platform->connection, window->window,
                                      XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT,
                                      window->askedSize);
        window->sizeUntilNs = mwinMonotonicNow() + DEADLINE_NS;
        break;
    case mwin_x11AskShow:
        Map(platform, window);
        break;
    case mwin_x11AskAbove:
        ChangeState(platform, window->window, window->above ? stateAdd : stateRemove,
                    platform->atoms[mwin_atomNetWmStateAbove], 0);
        break;
    case mwin_x11AskMode:
        AskNext(platform, window, false);
        break;
    case mwin_x11AskFocus:
        Focus(platform, window);
        break;
    case mwin_x11AskCount:
        break;
    }
}

// Sends what is asked now, or has it wait until it is heard.
static void SendOrWait(mwinX11Platform* platform, mwinX11Window* window, mwinX11Ask ask)
{
    if (!IsHeard(window, ask))
    {
        Wait(window, ask);
        return;
    }
    Send(platform, window, ask);
}

void mwinX11PlaceWindow(mwinX11Platform* platform, mwinX11Window* window, int32_t x, int32_t y)
{
    window->askedPlace[0] = window->ownPlace[0] = (uint32_t)x;
    window->askedPlace[1] = window->ownPlace[1] = (uint32_t)y;
    window->ownPlaced = true;
    SendOrWait(platform, window, mwin_x11AskPlace);
}

void mwinX11SizeWindow(mwinX11Platform* platform, mwinX11Window* window, uint32_t width,
                       uint32_t height)
{
    window->askedSize[0] = width;
    window->askedSize[1] = height;
    SendOrWait(platform, window, mwin_x11AskSize);
}

void mwinX11KeepAbove(mwinX11Platform* platform, mwinX11Window* window, bool above)
{
    window->above = above;
    SendOrWait(platform, window, mwin_x11AskAbove);
}

void mwinX11FocusWindow(mwinX11Platform* platform, mwinX11Window* window)
{
    // One asked for before this one, still waiting, would take it back.
    for (uint32_t i = 0; i < platform->context->limits.windows; i++)
    {
        Drop(&platform->windows[i], mwin_x11AskFocus);
    }
    SendOrWait(platform, window, mwin_x11AskFocus);
}

int mwinX11RequestMode(mwinX11Platform* platform, mwinX11Window* window, uint32_t index,
                       mwinWindowMode mode, int32_t monitor)
{
    if (!platform->windowManager)
    {
        return mwin_outcomeUnsupported;
    }
    if (mode == mwin_modeMinimized)
    {
        // Nor has a minimized one, which it would bring back.
        Drop(window, mwin_x11AskFocus);
    }
    if (window->withdrawn)
    {
        // The window manager answers for no hidden window: it shows in the
        // mode the program gave it.
        window->hiddenMode = mode;
        if (ChoosePlaceOn(platform, window, monitor))
        {
            SendOrWait(platform, window, mwin_x11AskPlace);
        }
        KeepMode(platform, window, mode);
        return mwin_outcomeDone;
    }
    // From here on windowed may be what the program wants. One that changes its
    // frame may still lose what it wants.
    bool maximizes =
        mode == mwin_modeMaximized || (mode == mwin_modeBorderlessFullscreen && window->maximized);
    if (mode != mwin_modeMinimized)
    {
        window->maximizesUntilNs =
            window->redecorated && maximizes ? mwinMonotonicNow() + DEADLINE_NS : 0;
        window->maximizesBeneath = mode == mwin_modeBorderlessFullscreen;
    }
    window->givesOwn = window->redecorated && mode == mwin_modeWindowed &&
                       (window->givesOwn || window->askedMode >= 0 ||
                        platform->context->windows[window->slot].state.mode != mode);
    window->modeRequest = (int32_t)index;
    window->modeMonitor = monitor;
    if (window->askedMode < 0)
    {
        // Else asked for once the window manager answered the one before.
        SendOrWait(platform, window, mwin_x11AskMode);
    }
    return -1;
}

void mwinX11Show(mwinX11Platform* platform, mwinX11Window* window)
{
    if (window->withdrawn)
    {
        SendOrWait(platform, window, mwin_x11AskShow);
    }
}

void mwinX11Hide(mwinX11Platform* platform, mwinX11Window* window)
{
    const mwinWindow* core = &platform->context->windows[window->slot];
    // A hidden window has no keyboard to come back with.
    Drop(window, mwin_x11AskShow);
    Drop(window, mwin_x11AskFocus);
    if (window->withdrawn)
    {
        return;
    }
    if (!window->unsettled)
    {
        window->hiddenMode =
            window->askedMode >= 0 ? (mwinWindowMode)window->askedMode : core->state.mode;
    }
    // A mode in flight may size it still.
    window->hiddenInMode =
        window->unsettled || window->askedMode >= 0 || core->state.mode != mwin_modeWindowed;
    window->withdrawn = true;
    window->frameUntilNs = 0;
    window->refillsUntilNs = 0;
    window->maximizesUntilNs = 0;
    window->redecorated = false;
    window->givesOwn = false;
    window->heldStill = window->managed;
    if (!window->managed)
    {
        mwinX11NoteLeft(platform, window);
    }
    window->askedMode = -1;
    window->leaving = false;
    int32_t request = window->modeRequest;
    if (request >= 0)
    {
        window->modeRequest = -1;
        window->hiddenMode = core->requests[request].value.mode.kind;
        if (ChoosePlaceOn(platform, window, window->modeMonitor))
        {
            SendOrWait(platform, window, mwin_x11AskPlace);
        }
    }
    KeepMode(platform, window, window->hiddenMode);
    if (request >= 0)
    {
        mwinComplete(platform->context, window->slot, (uint32_t)request, mwin_outcomeDone);
    }
    SendOrWait(platform, window, mwin_x11AskHide);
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
    mwinWindowMode mode = ReadMode(platform, window, false);
    if (mwinX11OnRefill(platform, window, mode))
    {
        return;
    }
    KeepMode(platform, window, mode);
    if (window->askedMode >= 0)
    {
        // One not asked for yet waits its turn, after a place and a size.
        AskNext(platform, window, false);
    }
}

// Maximizes a window beneath full screen once more. Mutter hears that of none
// that is in full screen, so it leaves that for it, and has its own size and
// place in between, which Mutter keeps for when it is windowed again. All of
// it goes out at once.
static void MaximizeBeneath(const mwinX11Platform* platform, mwinX11Window* window)
{
    const xcb_atom_t* atoms = platform->atoms;
    uint32_t own[4] = {0, 0, window->ownWidth, window->ownHeight};
    mwinX11BeginRefill(platform, window, own);
    ChangeState(platform, window->window, stateRemove, atoms[mwin_atomNetWmStateFullscreen], 0);
    platform->api.configureWindow(platform->connection, window->window,
                                  XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y |
                                      XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT,
                                  own);
    ChangeState(platform, window->window, stateAdd, atoms[mwin_atomNetWmStateMaximizedVert],
                atoms[mwin_atomNetWmStateMaximizedHorz]);
    ChangeState(platform, window->window, stateAdd, atoms[mwin_atomNetWmStateFullscreen], 0);
}

void mwinX11KeepMaximized(const mwinX11Platform* platform, mwinX11Window* window)
{
    mwinWindowMode mode = platform->context->windows[window->slot].state.mode;
    bool fullscreen = mode == mwin_modeBorderlessFullscreen;
    if (window->maximizesUntilNs != 0 && mode == mwin_modeMinimized)
    {
        // What it lost beneath is mended once it is back. Where nothing was
        // lost in time, what becomes of it is the user's.
        uint64_t now = mwinMonotonicNow();
        uint64_t kept = now < window->maximizesUntilNs ? window->maximizesUntilNs : 0;
        window->maximizesUntilNs = window->maximized ? kept : now + DEADLINE_NS;
        return;
    }
    if (window->maximizesUntilNs == 0 || (mode != mwin_modeWindowed && !fullscreen) ||
        window->withdrawn || window->unsettled || window->askedMode >= 0 ||
        window->modeRequest >= 0 || (window->refillsUntilNs != 0 && window->refillSent))
    {
        return;
    }
    if (mwinMonotonicNow() >= window->maximizesUntilNs)
    {
        window->maximizesUntilNs = 0;
    }
    else if (fullscreen && !window->maximized && window->maximizesBeneath)
    {
        window->maximizesUntilNs = 0;
        if (platform->fillsAlone < MWIN_X11_FILLS_ALONE)
        {
            MaximizeBeneath(platform, window);
        }
    }
    else if (!fullscreen && (mwinX11JustFramed(window) || mwinX11LostFrame(platform, window)))
    {
        window->maximizesUntilNs = 0;
        Ask(platform, window, mwin_modeMaximized);
    }
}

// Ends a wait, the one way there is: the window manager took the window, let
// go of it, or is late with either, or there is none. What waited goes out
// at the end of the pump.
static void EndWait(mwinX11Platform* platform, mwinX11Window* window, bool late)
{
    if (!window->withdrawn)
    {
        // WM_STATE may say minimized before _NET_WM_STATE does.
        mwinWindowMode kept = platform->context->windows[window->slot].state.mode;
        bool minimized = window->iconic &&
                         (window->hiddenMode == mwin_modeMinimized || kept == mwin_modeMinimized);
        // Read also for a minimized one: whether it is maximized beneath.
        mwinWindowMode read = ReadMode(platform, window, false);
        KeepMode(platform, window, minimized ? mwin_modeMinimized : read);
        // One not brought back in time was not given the mode to come back in.
        bool denied = late && window->iconic && window->hiddenMode != mwin_modeMinimized;
        window->askedMode = denied ? (int32_t)window->hiddenMode : -1;
        window->modeDeadlineNs = denied ? window->waitDeadlineNs : 0;
        bool minimizes = window->modeRequest >= 0 && platform->context->windows[window->slot]
                                                             .requests[window->modeRequest]
                                                             .value.mode.kind == mwin_modeMinimized;
        bool shows = !late && window->hiddenMode == mwin_modeMaximized;
        bool maximizes = shows && window->modeRequest < 0;
        window->maximizesUntilNs =
            maximizes || (shows && minimizes) ? mwinMonotonicNow() + DEADLINE_NS : 0;
        window->maximizesBeneath = false;
        mwinWindowMode mode = platform->context->windows[window->slot].state.mode;
        if (maximizes && mode == mwin_modeWindowed)
        {
            // Mutter does not always maximize one that is to show so.
            Ask(platform, window, mwin_modeMaximized);
        }
    }
    else if (!Waits(window, mwin_x11AskHide))
    {
        if (late)
        {
            // Mutter may have taken it for an unmapping of its own. One that
            // is only slow has it let go of by then, and makes nothing of it.
            TellWithdrawn(platform, window);
        }
        window->managed = false;
    }
    window->unsettled = false;
    window->mapping = false;
    AnswerVisible(platform, window, false);
}

void mwinX11SendWaiting(mwinX11Platform* platform)
{
    for (uint32_t slot = 0; slot < platform->context->limits.windows; slot++)
    {
        mwinX11Window* window = &platform->windows[slot];
        for (int i = 0; i < mwin_x11AskCount; i++)
        {
            // What is sent may begin the next wait, for those after it.
            mwinX11Ask ask = (mwinX11Ask)i;
            if (Waits(window, ask) && IsHeard(window, ask))
            {
                Drop(window, ask);
                Send(platform, window, ask);
            }
        }
        AnswerVisible(platform, window, false);
    }
}

// Goes on once the window manager has the window and has mapped it, or keeps
// it minimized: mapping is the last it does as it takes one, and what it is
// asked before may be lost.
static void Take(mwinX11Platform* platform, mwinX11Window* window)
{
    // Of one that is to come back, WM_STATE may say minimized once more before
    // it does.
    bool kept = window->iconic && window->hiddenMode == mwin_modeMinimized;
    if (window->unsettled && (window->held || !window->managed) && (window->mapped || kept))
    {
        EndWait(platform, window, false);
    }
}

void mwinX11OnMapped(mwinX11Platform* platform, uint32_t slot, bool mapped)
{
    mwinX11Window* window = &platform->windows[slot];
    window->mapped = mapped;
    KeepVisible(platform, window);
    window->mapping = window->mapping && !mapped;
    window->unmapping = window->unmapping && mapped;
    if (mapped && window->withdrawn && window->heldStill && !Waits(window, mwin_x11AskHide))
    {
        // Mutter maps one that is minimized as it takes it, and may come to
        // that after the program hid it: mapped, it would never be asked for
        // again.
        platform->api.unmapWindow(platform->connection, window->window);
        TellWithdrawn(platform, window);
    }
    if (mapped)
    {
        Take(platform, window);
    }
    AnswerVisible(platform, window, false);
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
        if (window->withdrawn && !Waits(window, mwin_x11AskHide))
        {
            // Late or not.
            mwinX11NoteLeft(platform, window);
        }
        if (window->withdrawn && window->managed && !window->unsettled)
        {
            EndWait(platform, window, false);
        }
        return;
    }
    window->managed = true;
    window->held = true;
    Take(platform, window);
    if (!window->unsettled && !window->withdrawn && window->askedMode >= 0)
    {
        AskNext(platform, window, false);
    }
}

void mwinX11OnFramed(const mwinX11Platform* platform, uint32_t slot)
{
    mwinX11Window* window = &platform->windows[slot];
    bool asked = window->askedMode == (int32_t)mwin_modeMaximized ||
                 window->askedMode == (int32_t)mwin_modeBorderlessFullscreen;
    if (asked && !window->withdrawn && !window->unsettled)
    {
        // Mutter frames a window it has shown already, and drops a mode that
        // it is asked for in between.
        SendMode(platform, window, (mwinWindowMode)window->askedMode);
    }
}

void mwinX11StartDeadlines(mwinX11Platform* platform, uint64_t now)
{
    for (uint32_t i = 0; i < platform->context->limits.windows; i++)
    {
        mwinX11Window* window = &platform->windows[i];
        window->waitDeadlineNs =
            window->waitDeadlineNs == 0 ? now + DEADLINE_NS : window->waitDeadlineNs;
        window->visibleDeadlineNs =
            window->visibleDeadlineNs == 0 ? now + DEADLINE_NS : window->visibleDeadlineNs;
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
        if (IsLate(window->frameUntilNs, now))
        {
            // A window manager without frames: none waits for it again, until
            // it puts one into a frame.
            window->frameUntilNs = 0;
            platform->framesNone = true;
        }
        if (IsBetween(window) && IsLate(window->waitDeadlineNs, now))
        {
            // It may have quit, and no later window is to wait for it.
            mwinX11FindManager(platform);
            EndWait(platform, window, true);
        }
        bool waits = Waits(window, mwin_x11AskShow) || Waits(window, mwin_x11AskHide);
        if (!waits && IsLate(window->visibleDeadlineNs, now))
        {
            AnswerVisible(platform, window, true);
        }
        if (window->askedMode >= 0 && IsLate(window->modeDeadlineNs, now))
        {
            AskNext(platform, window, true);
        }
    }
}
