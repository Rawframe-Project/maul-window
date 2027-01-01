// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A RandR monitor of a test's own, apart from the X server's.

#ifndef MAUL_WINDOW_TEST_X11_SET_MONITOR_H
#define MAUL_WINDOW_TEST_X11_SET_MONITOR_H

#include <stdint.h>
#include <sys/uio.h>
#include <xcb/randr.h>
#include <xcb/xcb.h>
#include <xcb/xcbext.h>

// Sets the test's monitor, not tied to any output, as xrandr
// --setmonitor does; built here as test_x11_monitor.c says why.
static inline void SetMonitor(xcb_connection_t* connection, xcb_window_t root, xcb_atom_t name,
                              int16_t x, uint16_t width, uint16_t height)
{
    static const xcb_protocol_request_t request = {2, &xcb_randr_id, XCB_RANDR_SET_MONITOR, 1};
    struct
    {
        uint8_t major;
        uint8_t minor;
        uint16_t length;
        xcb_window_t window;
    } head = {0, 0, 0, root};
    xcb_randr_monitor_info_t info = {
        .name = name,
        .x = x,
        .y = 0,
        .width = width,
        .height = height,
        .width_in_millimeters = 100,
        .height_in_millimeters = 60,
    };
    struct iovec parts[4] = {
        [2] = {&head, sizeof(head)},
        [3] = {&info, sizeof(info)},
    };
    (void)xcb_send_request(connection, 0, parts + 2, &request);
    xcb_flush(connection);
}

#endif // MAUL_WINDOW_TEST_X11_SET_MONITOR_H
