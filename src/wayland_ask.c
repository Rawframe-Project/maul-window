// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// What is asked of a compositor, and when it had read it.

#include "wayland_ask.h"

#include <math.h>

struct wl_callback* mwinWaylandAwaitRead(mwinWaylandWindow* window,
                                         const struct wl_callback_listener* listener)
{
    const mwinWaylandApi* api = &window->platform->api;
    struct wl_callback* read =
        mwinWlRequest(api, window->platform->display, WL_DISPLAY_SYNC, &wl_callback_interface, 0);
    mwinWlListen(api, read, listener, window);
    return read;
}

void mwinWaylandForgetMinimize(mwinWaylandWindow* window)
{
    if (window->minimizeRead != nullptr)
    {
        window->platform->api.proxyDestroy((struct wl_proxy*)window->minimizeRead);
        window->minimizeRead = nullptr;
    }
}

static void OnMinimizeRead(void* data, struct wl_callback* callback, uint32_t serial)
{
    (void)callback;
    (void)serial;
    mwinWaylandForgetMinimize(data);
}

static const struct wl_callback_listener s_minimizeReadListener = {OnMinimizeRead};

void mwinWaylandMinimize(mwinWaylandWindow* window)
{
    mwinContext* context = window->platform->context;
    (void)mwinWlRequest(&window->platform->api, window->toplevel, XDG_TOPLEVEL_SET_MINIMIZED,
                        nullptr, 0);
    mwinWaylandForgetMinimize(window);
    window->minimizeRead = mwinWaylandAwaitRead(window, &s_minimizeReadListener);
    window->minimized = true;
    if (context->windows[window->slot].state.mode != mwin_modeMinimized)
    {
        mwinEvent event = {0};
        event.kind = mwin_eventModeChanged;
        event.timeNs = mwinMonotonicNow();
        event.data.mode = mwin_modeMinimized;
        mwinPost(context, window->slot, &event);
    }
}

// How long the renderer may take to show a size.
#define SHOWN_NS 500000000u

static void OnSizeRead(void* data, struct wl_callback* callback, uint32_t serial);
static void OnSizeShown(void* data, struct wl_callback* callback, uint32_t time);

static const struct wl_callback_listener s_sizeReadListener = {OnSizeRead};
static const struct wl_callback_listener s_sizeShownListener = {OnSizeShown};

static void AwaitShown(mwinWaylandWindow* window)
{
    const mwinWaylandApi* api = &window->platform->api;
    window->sizeShown =
        mwinWlRequest(api, window->surface, WL_SURFACE_FRAME, &wl_callback_interface, 0);
    mwinWlListen(api, window->sizeShown, &s_sizeShownListener, window);
}

static void OnSizeRead(void* data, struct wl_callback* callback, uint32_t serial)
{
    (void)callback;
    (void)serial;
    mwinWaylandWindow* window = data;
    window->platform->api.proxyDestroy((struct wl_proxy*)window->sizeRead);
    window->sizeRead =
        window->sizeReadAnew ? mwinWaylandAwaitRead(window, &s_sizeReadListener) : nullptr;
    window->sizeReadAnew = false;
    window->sizeUntilNs = mwinMonotonicNow() + SHOWN_NS;
}

static void OnSizeShown(void* data, struct wl_callback* callback, uint32_t time)
{
    (void)callback;
    (void)time;
    mwinWaylandWindow* window = data;
    window->platform->api.proxyDestroy((struct wl_proxy*)window->sizeShown);
    window->sizeShown = nullptr;
    if (window->sizeShownAnew)
    {
        window->sizeShownAnew = false;
        AwaitShown(window);
    }
}

void mwinWaylandAskSize(mwinWaylandWindow* window)
{
    window->sizeDoubted = true;
    window->sizeMissed = false;
    window->sizeBounds[0] = window->bounds[0];
    window->sizeBounds[1] = window->bounds[1];
    window->sizeCrossesMode = window->sizeCrossesMode || window->modeRequest >= 0;
    // One of each is under way at a time, as the program may ask each frame.
    if (window->sizeRead != nullptr)
    {
        window->sizeReadAnew = true;
    }
    else
    {
        window->sizeRead = mwinWaylandAwaitRead(window, &s_sizeReadListener);
    }
    if (window->sizeShown != nullptr)
    {
        window->sizeShownAnew = true;
    }
    else
    {
        AwaitShown(window);
    }
}

// Whether the size that the compositor has for the window may be that from
// before a mode, which it was given before it knew the one asked for last.
MWIN_NODISCARD static bool IsFromBeforeMode(const mwinWaylandWindow* window)
{
    return window->sizeMissed || (window->sizeCrossesMode && window->modeRequest >= 0);
}

// Whether the compositor may have sent what it proposes without knowing the
// size asked for last: before it had read the request, or before the renderer's
// next picture, from which the size counts, or as it still has the one from
// before a mode. Until then it repeats the size before with whatever it tells,
// and nothing says which request it answers.
MWIN_NODISCARD static bool IsUnknown(const mwinWaylandWindow* window)
{
    bool unread = window->sizeRead != nullptr;
    bool unshown = window->sizeShown != nullptr && mwinMonotonicNow() < window->sizeUntilNs;
    return window->sizeDoubted && (unread || unshown || IsFromBeforeMode(window));
}

void mwinWaylandMissSize(mwinWaylandWindow* window)
{
    window->sizeMissed = IsUnknown(window);
}

mwinSize mwinWaylandNamedSize(mwinWaylandWindow* window, mwinSize named)
{
    bool same = named.width == roundf(window->ownSize.width) &&
                named.height == roundf(window->ownSize.height);
    if (window->proposedSized || (!same && !IsUnknown(window)))
    {
        window->sizeDoubted = false;
        window->sizeMissed = false;
        // The compositor knows whole units only.
        window->ownSize = same ? window->ownSize : named;
        return window->ownSize;
    }
    // Its own size says nothing of whether the compositor knows it: it may be
    // one that the window had before too.
    if (!same && IsFromBeforeMode(window))
    {
        // It learns the size from the next picture, and not from one before.
        mwinWaylandAskSize(window);
    }
    window->sizeMissed = false;
    return window->ownSize;
}

void mwinWaylandForgetSize(mwinWaylandWindow* window)
{
    const mwinWaylandApi* api = &window->platform->api;
    if (window->sizeRead != nullptr)
    {
        api->proxyDestroy((struct wl_proxy*)window->sizeRead);
        window->sizeRead = nullptr;
    }
    if (window->sizeShown != nullptr)
    {
        api->proxyDestroy((struct wl_proxy*)window->sizeShown);
        window->sizeShown = nullptr;
    }
}
