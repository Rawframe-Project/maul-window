// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen

#include "x11_place.h"

#include "allocator.h"
#include "core.h"
#include "monotonic.h"
#include "x11_ask.h"
#include "x11_found.h"
#include "x11_reply.h"

#include <string.h>

// How long a window manager may take to say that it gave a window a mode, once
// it sized it, and to change its frame.
#define DEADLINE_NS 500000000u

// How long after a window was put into its frame nobody has acted on it yet.
#define FRAMED_NS 100000000u

MWIN_NODISCARD static bool IsPopup(const mwinX11Platform* platform, uint32_t slot)
{
    return platform->context->windows[slot].def.kind != mwin_windowNormal;
}

MWIN_NODISCARD static bool Waits(const mwinX11Window* window, mwinX11Ask ask)
{
    return (window->waits & (1u << ask)) != 0;
}

// Whether the window is as large as its monitor and has not been so for long:
// it may have a mode nobody has heard of yet, and that is not its own size.
MWIN_NODISCARD static bool FillsMonitor(const mwinX11Platform* platform,
                                        const mwinX11Window* window)
{
    const mwinContext* context = platform->context;
    bool own = window->width == window->ownWidth && window->height == window->ownHeight;
    if (own || window->monitor < 0 || context->monitors[window->monitor].status != mwin_slotLive)
    {
        return false;
    }
    mwinPixelRect bounds = context->monitors[window->monitor].info.bounds;
    return window->width >= (uint32_t)bounds.width && window->height >= (uint32_t)bounds.height &&
           mwinMonotonicNow() - window->seenNs < DEADLINE_NS;
}

void mwinX11KeepOwn(const mwinX11Platform* platform, mwinX11Window* window)
{
    uint64_t now = mwinMonotonicNow();
    bool sameSize = window->width == window->seenWidth && window->height == window->seenHeight;
    bool samePlace = window->x == window->seenX && window->y == window->seenY;
    window->seenNs = sameSize && samePlace ? window->seenNs : now;
    mwinWindowMode mode = platform->context->windows[window->slot].state.mode;
    bool settled = !window->withdrawn && !window->unsettled && window->askedMode < 0;
    // Mutter takes a mode away for a moment as it changes the frame, and
    // leaves the window elsewhere in another size.
    bool changes = window->maximizesUntilNs != 0 || window->redecorated;
    if (settled && !changes && mode == mwin_modeWindowed && !FillsMonitor(platform, window))
    {
        if (sameSize && !Waits(window, mwin_x11AskSize) && now >= window->sizeUntilNs)
        {
            window->ownWidth = window->width;
            window->ownHeight = window->height;
        }
        if (samePlace && !Waits(window, mwin_x11AskPlace) && now >= window->placeUntilNs)
        {
            window->ownPlace[0] = (uint32_t)window->x;
            window->ownPlace[1] = (uint32_t)window->y;
            window->ownPlaced = true;
        }
    }
    window->seenX = window->x;
    window->seenY = window->y;
    window->seenWidth = window->width;
    window->seenHeight = window->height;
}

bool mwinX11FindPlace(const mwinX11Platform* platform, const mwinX11Window* window,
                      int32_t place[2])
{
    const mwinX11Api* api = &platform->api;
    xcb_translate_coordinates_reply_t* reply = api->translateCoordinatesReply(
        platform->connection,
        api->translateCoordinates(platform->connection, window->window, platform->screen->root, 0,
                                  0),
        nullptr);
    if (reply == nullptr)
    {
        return false;
    }
    place[0] = reply->dst_x;
    place[1] = reply->dst_y;
    mwinReleaseSystemMemory(reply);
    return true;
}

void mwinX11NoteLeft(const mwinX11Platform* platform, mwinX11Window* window)
{
    window->left = mwinX11FindPlace(platform, window, window->leftPlace);
    window->leftSize[0] = window->width;
    window->leftSize[1] = window->height;
    window->heldStill = false;
}

bool mwinX11TakesOwnPlace(const mwinX11Platform* platform, const mwinX11Window* window)
{
    int32_t now[2];
    if (!window->ownPlaced || IsPopup(platform, window->slot) ||
        !mwinX11FindPlace(platform, window, now))
    {
        return false;
    }
    bool left = window->left && now[0] == window->leftPlace[0] && now[1] == window->leftPlace[1];
    bool asked =
        now[0] == (int32_t)window->askedPlace[0] && now[1] == (int32_t)window->askedPlace[1];
    if (window->hiddenMode == mwin_modeWindowed || window->hiddenMode == mwin_modeMinimized)
    {
        // Fullscreen may be for the monitor it was placed on since.
        return left || asked || window->heldStill || window->framed;
    }
    // One that is to fill a monitor fills the one it is on: where it was
    // placed for that, or where it was hidden in such a mode.
    return left && !window->hiddenInMode;
}

bool mwinX11TakesOwnSize(const mwinX11Platform* platform, const mwinX11Window* window)
{
    bool left = window->left && window->width == window->leftSize[0] &&
                window->height == window->leftSize[1];
    return !IsPopup(platform, window->slot) && (left || window->heldStill || window->framed);
}

// How high a window manager's frame is above and below the window's content.
MWIN_NODISCARD static uint64_t FrameHeight(const mwinX11Platform* platform,
                                           const mwinX11Window* window)
{
    const mwinX11Api* api = &platform->api;
    xcb_get_property_reply_t* reply = mwinX11CheckProperty(
        api, api->getPropertyReply(platform->connection,
                                   api->getProperty(platform->connection, 0, window->window,
                                                    platform->atoms[mwin_atomNetFrameExtents],
                                                    XCB_ATOM_CARDINAL, 0, 4),
                                   nullptr));
    // Left, right, top and bottom.
    uint32_t extents[4] = {0};
    if (reply != nullptr && mwinX11PropertyBytes(reply) == sizeof(extents))
    {
        memcpy(extents, api->getPropertyValue(reply), sizeof(extents));
    }
    mwinReleaseSystemMemory(reply);
    return (uint64_t)extents[2] + extents[3];
}

bool mwinX11JustFramed(const mwinX11Window* window)
{
    return window->framed && mwinMonotonicNow() - window->framedNs < FRAMED_NS;
}

bool mwinX11LostFrame(const mwinX11Platform* platform, const mwinX11Window* window)
{
    return window->width == window->ownWidth && window->height < window->ownHeight &&
           window->ownHeight - window->height <= FrameHeight(platform, window);
}

void mwinX11OnRedecorated(mwinX11Platform* platform, mwinX11Window* window, bool decorated)
{
    if (!platform->windowManager || window->withdrawn || IsPopup(platform, window->slot))
    {
        return;
    }
    uint64_t untilNs = mwinMonotonicNow() + DEADLINE_NS;
    // One that is in a frame without decoration stays in it.
    bool waits =
        decorated && !window->framed && !platform->framesNone && mwinX11TellsFrames(platform);
    window->frameUntilNs = waits ? untilNs : 0;
    window->redecorated = true;
    window->redecoratedUntilNs = untilNs;
    window->mendedHeight = 0;
    window->frameHeight = FrameHeight(platform, window);
    // The mode it is to have: what was asked for last, or has.
    const mwinWindow* core = &platform->context->windows[window->slot];
    mwinWindowMode mode = window->modeRequest >= 0
                              ? core->requests[window->modeRequest].value.mode.kind
                          : window->askedMode >= 0 ? (mwinWindowMode)window->askedMode
                                                   : core->state.mode;
    if (mode == mwin_modeMaximized || (mode == mwin_modeBorderlessFullscreen &&
                                       (window->maximized || window->refillsUntilNs != 0)))
    {
        window->maximizesUntilNs = untilNs;
        window->maximizesBeneath = mode == mwin_modeBorderlessFullscreen;
    }
    // Asked back just before it.
    window->givesOwn =
        window->givesOwn || (mode == mwin_modeWindowed && core->state.mode != mwin_modeWindowed);
}

// Whether the window is further from its own place than a frame moves its
// content.
MWIN_NODISCARD static bool IsAway(const mwinX11Platform* platform, const mwinX11Window* window)
{
    int64_t frame = (int64_t)FrameHeight(platform, window);
    frame = frame > (int64_t)window->frameHeight ? frame : (int64_t)window->frameHeight;
    int64_t across = (int64_t)window->x - (int32_t)window->ownPlace[0];
    int64_t down = (int64_t)window->y - (int32_t)window->ownPlace[1];
    return window->ownPlaced &&
           (across > frame || across < -frame || down > frame || down < -frame);
}

bool mwinX11LostOwn(const mwinX11Platform* platform, mwinX11Window* window)
{
    uint64_t now = mwinMonotonicNow();
    mwinWindowMode mode = platform->context->windows[window->slot].state.mode;
    bool settled = !window->withdrawn && !window->unsettled && window->askedMode < 0 &&
                   window->modeRequest < 0;
    if (!window->redecorated || !settled || mode != mwin_modeWindowed)
    {
        // In a mode it has the mode's size, and its own only after that.
        window->redecoratedUntilNs = now + DEADLINE_NS;
        return false;
    }
    window->redecorated = now < window->redecoratedUntilNs;
    window->givesOwn = window->givesOwn && window->redecorated;
    if (!window->redecorated || Waits(window, mwin_x11AskSize))
    {
        return false;
    }
    // Higher by the frame it was in, or lower by the one it is in now.
    bool higher = window->width == window->ownWidth && window->height > window->ownHeight &&
                  window->height - window->ownHeight <= window->frameHeight;
    bool other =
        window->givesOwn && (window->width != window->ownWidth ||
                             window->height != window->ownHeight || IsAway(platform, window));
    bool framed =
        window->height != window->mendedHeight && (higher || mwinX11LostFrame(platform, window));
    if (!framed && !other)
    {
        return false;
    }
    window->mendedHeight = window->height;
    return true;
}

void mwinX11OnReparented(mwinX11Platform* platform, uint32_t slot, bool framed)
{
    mwinX11Window* window = &platform->windows[slot];
    window->framed = framed;
    window->framedNs = mwinMonotonicNow();
    platform->framesNone = platform->framesNone && !framed;
    if (window->frameUntilNs != 0 && framed)
    {
        window->frameUntilNs = 0;
        uint64_t untilNs = mwinMonotonicNow() + DEADLINE_NS;
        window->redecoratedUntilNs = untilNs;
        window->maximizesUntilNs = window->maximizesUntilNs != 0 ? untilNs : 0;
    }
    if (!framed && window->withdrawn && !window->heldStill)
    {
        // Mutter does it once WM_STATE is gone. What a window that shows
        // already was given comes after it: the window manager carries that
        // out, in order.
        mwinX11NoteLeft(platform, window);
    }
}

void mwinX11CenterOn(const mwinX11Platform* platform, int32_t monitor, const uint32_t size[2],
                     uint32_t placeOut[2])
{
    mwinPixelRect area = platform->context->monitors[monitor].info.bounds;
    int64_t x = (int64_t)area.x + ((int64_t)area.width - (int64_t)size[0]) / 2;
    int64_t y = (int64_t)area.y + ((int64_t)area.height - (int64_t)size[1]) / 2;
    placeOut[0] = (uint32_t)(int32_t)(x > area.x ? x : area.x);
    placeOut[1] = (uint32_t)(int32_t)(y > area.y ? y : area.y);
}

// Whether the middle of the window in its own place is on a monitor.
MWIN_NODISCARD static bool IsOwnOn(const mwinX11Platform* platform, const mwinX11Window* window,
                                   int32_t monitor)
{
    mwinPixelRect area = platform->context->monitors[monitor].info.bounds;
    int64_t x = (int64_t)(int32_t)window->ownPlace[0] + window->ownWidth / 2;
    int64_t y = (int64_t)(int32_t)window->ownPlace[1] + window->ownHeight / 2;
    return window->ownPlaced && x >= area.x && x < (int64_t)area.x + area.width && y >= area.y &&
           y < (int64_t)area.y + area.height;
}

void mwinX11BeginRefill(const mwinX11Platform* platform, mwinX11Window* window,
                        uint32_t placeOut[2])
{
    // A size held back before counts until another is told.
    window->refillsUntilNs =
        window->refillsUntilNs != 0 ? window->refillsUntilNs : mwinMonotonicNow() + DEADLINE_NS;
    window->refillSent = true;
    window->refillLeft = false;
    window->refilled = false;
    const uint32_t size[2] = {window->ownWidth, window->ownHeight};
    int32_t monitor = window->monitor;
    bool live = monitor >= 0 && platform->context->monitors[monitor].status == mwin_slotLive;
    if (live && !IsOwnOn(platform, window, monitor))
    {
        mwinX11CenterOn(platform, monitor, size, placeOut);
        return;
    }
    placeOut[0] = window->ownPlaced ? window->ownPlace[0] : (uint32_t)window->x;
    placeOut[1] = window->ownPlaced ? window->ownPlace[1] : (uint32_t)window->y;
}

// Whether a size in full screen is not that of the monitor, with maximized
// beneath it that the window manager may still take away. Mutter tells the size
// first, and then the mode.
MWIN_NODISCARD static bool MayLoseBeneath(const mwinX11Platform* platform,
                                          const mwinX11Window* window, uint32_t width,
                                          uint32_t height)
{
    const mwinContext* context = platform->context;
    if (window->maximizesUntilNs == 0 || !window->maximizesBeneath || window->withdrawn ||
        window->unsettled || window->askedMode >= 0 || window->modeRequest >= 0 ||
        window->monitor < 0 || context->monitors[window->monitor].status != mwin_slotLive ||
        context->windows[window->slot].state.mode != mwin_modeBorderlessFullscreen)
    {
        return false;
    }
    mwinPixelRect bounds = context->monitors[window->monitor].info.bounds;
    return width < (uint32_t)bounds.width || height < (uint32_t)bounds.height;
}

bool mwinX11HoldsPlace(const mwinX11Platform* platform, mwinX11Window* window,
                       const xcb_configure_notify_event_t* event)
{
    bool holds = window->refillsUntilNs != 0;
    if (!holds || !window->refillSent)
    {
        bool lost = MayLoseBeneath(platform, window, event->width, event->height);
        if (lost && !holds)
        {
            window->refillsUntilNs = mwinMonotonicNow() + DEADLINE_NS;
            window->refillSent = false;
            window->refillLeft = false;
            window->refilled = false;
        }
        window->refillsUntilNs = lost ? window->refillsUntilNs : 0;
        holds = lost;
    }
    window->refillMoves = holds;
    window->refillPlace = *event;
    return holds;
}

bool mwinX11OnRefill(mwinX11Platform* platform, mwinX11Window* window, mwinWindowMode mode)
{
    if (window->refillsUntilNs == 0 || mode == mwin_modeMinimized)
    {
        return false;
    }
    bool fills = mode == mwin_modeBorderlessFullscreen;
    window->refillLeft = window->refillLeft || !fills;
    if (!window->refillSent)
    {
        return fills;
    }
    window->refilled = fills && (window->maximized || window->refillLeft);
    if (window->refilled && window->maximized)
    {
        platform->fillsAlone = 0;
    }
    else if (window->refilled)
    {
        // Mutter may have changed the frame once more just then: again, where
        // that is not what this window manager always does.
        platform->fillsAlone += platform->fillsAlone < MWIN_X11_FILLS_ALONE;
        window->refillSent = platform->fillsAlone == MWIN_X11_FILLS_ALONE;
        window->refillLeft = window->refillSent;
        window->maximizesUntilNs = window->refillSent ? 0 : window->refillsUntilNs;
    }
    return true;
}

bool mwinX11EndRefill(mwinX11Window* window)
{
    const xcb_configure_notify_event_t* place = &window->refillPlace;
    bool sized =
        !window->refillMoves || (place->width == window->width && place->height == window->height);
    // One that was not sent out of it yet left by itself, or is asked to.
    bool over = window->refillSent ? window->refilled && sized
                                   : window->refillLeft || window->modeRequest >= 0;
    if (window->refillsUntilNs == 0 || (!over && mwinMonotonicNow() < window->refillsUntilNs))
    {
        return false;
    }
    window->refillsUntilNs = 0;
    return true;
}
