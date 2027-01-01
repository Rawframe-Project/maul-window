// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen

#include "x11_found.h"

#include "allocator.h"
#include "x11_reply.h"

#include <string.h>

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

// Whether the window manager lists a property as one it keeps.
MWIN_NODISCARD static bool Supports(const mwinX11Platform* platform, xcb_atom_t property)
{
    const mwinX11Api* api = &platform->api;
    xcb_get_property_reply_t* reply = mwinX11CheckProperty(
        api, api->getPropertyReply(platform->connection,
                                   api->getProperty(platform->connection, 0, platform->screen->root,
                                                    platform->atoms[mwin_atomNetSupported],
                                                    XCB_ATOM_ATOM, 0, 1024),
                                   nullptr));
    bool listed = false;
    const xcb_atom_t* atoms = reply != nullptr ? api->getPropertyValue(reply) : nullptr;
    size_t count = reply != nullptr ? mwinX11PropertyBytes(reply) / sizeof(xcb_atom_t) : 0;
    for (size_t i = 0; i < count; i++)
    {
        listed |= atoms[i] == property;
    }
    mwinReleaseSystemMemory(reply);
    return listed;
}

void mwinX11FindManager(mwinX11Platform* platform)
{
    xcb_window_t check = CheckWindow(platform, platform->screen->root);
    platform->windowManager = check != 0 && CheckWindow(platform, check) == check;
    platform->framesNone = false;
    platform->fillsAlone = false;
}

bool mwinX11TellsFrames(const mwinX11Platform* platform)
{
    return platform->windowManager && Supports(platform, platform->atoms[mwin_atomNetFrameExtents]);
}
