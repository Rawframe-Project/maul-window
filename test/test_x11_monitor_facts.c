// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The facts an X11 monitor's output gives, set on the X server's own
// output by the test's connection as a driver would: an EDID with HDR
// static metadata gives the luminances, HDR staying off as X11 never
// shows it; `vrr_capable` gives variable refresh, turned off it is told
// as a change, and deleted, as a driver without it, it is unknown; a mode
// with timings, set on the output's CRTC, gives the refresh rate. The
// properties are deleted and the mode put back after. Skipped (exit status 77) without DISPLAY or
// RandR 1.5.

#include "test_harness.h"
#include "x11_display.h"

#include "maul-window/event.h"
#include "maul-window/monitor.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <xcb/randr.h>
#include <xcb/xcb.h>

#define DEADLINE_NS 5000000000ull
// The HDR block's code for the most luminance, and what it names.
#define PEAK_CODE 115
// A 1280 by 800 mode's timings: 71 MHz over 1440 by 823 is 59.910 Hz.
#define DOT_CLOCK 71000000u
#define HTOTAL    1440u
#define VTOTAL    823u
#define REFRESH   59910u

typedef enum Phase
{
    phaseStart,
    phaseOff,
    phaseGone,
    phaseDone,
} Phase;

typedef struct Program
{
    xcb_connection_t* connection;
    xcb_randr_output_t output;
    xcb_atom_t vrr;
    Phase phase;
    uint64_t startNs;
    bool changed;
    bool timedOut;
} Program;

static uint64_t NowNs(void)
{
    struct timespec now;
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec;
}

static xcb_atom_t Intern(xcb_connection_t* connection, const char* name)
{
    xcb_intern_atom_reply_t* reply = xcb_intern_atom_reply(
        connection, xcb_intern_atom(connection, 0, (uint16_t)strlen(name), name), nullptr);
    xcb_atom_t atom = reply != nullptr ? reply->atom : XCB_ATOM_NONE;
    free(reply);
    return atom;
}

// An EDID of a base block and a CTA-861 extension holding HDR static
// metadata (PQ, the most at PEAK_CODE, the frame average at 90).
static void MakeEdid(uint8_t* bytes)
{
    static const uint8_t header[8] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
    static const uint8_t blocks[] = {0xE6, 0x06, 0x05, 0x01, PEAK_CODE, 90, 0};
    memset(bytes, 0, 256);
    memcpy(bytes, header, sizeof(header));
    bytes[126] = 1;
    bytes[128] = 0x02;
    bytes[129] = 3;
    bytes[130] = (uint8_t)(4 + sizeof(blocks));
    memcpy(bytes + 132, blocks, sizeof(blocks));
    for (int b = 0; b < 2; b++)
    {
        uint8_t sum = 0;
        for (int i = 0; i < 127; i++)
        {
            sum = (uint8_t)(sum + bytes[b * 128 + i]);
        }
        bytes[b * 128 + 127] = (uint8_t)(0x100 - sum);
    }
}

static void SetVrr(const Program* program, uint32_t capable)
{
    xcb_randr_change_output_property(program->connection, program->output, program->vrr,
                                     XCB_ATOM_CARDINAL, 32, XCB_PROP_MODE_REPLACE, 1, &capable);
    xcb_flush(program->connection);
}

static bool First(mwinContext* context, mwinMonitorInfo* infoOut)
{
    mwinMonitorId ids[8];
    size_t count = 0;
    return mwinContext_GetMonitors(context, ids, 8, &count) == mwin_success && count > 0 &&
           mwinMonitor_GetInfo(context, ids[0], infoOut) == mwin_success;
}

static mwinResult Init(mwinContext* context, void* user)
{
    (void)context;
    Program* program = user;
    program->startNs = NowNs();
    return mwin_success;
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        program->changed = program->changed || event.kind == mwin_eventMonitorChanged;
    }
    mwinMonitorInfo info;
    if (program->phase == phaseStart && First(context, &info))
    {
        float peak = 50.0f * exp2f((float)PEAK_CODE / 32.0f);
        CHECK(info.hdr.known && !info.hdr.active && fabsf(info.hdr.peakNits - peak) < 1.0f &&
                  info.hdr.fullFrameNits > 0.0f && info.hdr.headroom == 1.0f &&
                  info.variableRefresh == mwin_yes,
              "the EDID's luminances with HDR off, and variable refresh");
        CHECK(info.refreshMilliHz == REFRESH, "the refresh rate of the CRTC's mode");
        SetVrr(program, 0);
        program->phase = phaseOff;
        program->startNs = NowNs();
    }
    else if (program->phase == phaseOff && program->changed && First(context, &info) &&
             info.variableRefresh == mwin_no)
    {
        xcb_randr_delete_output_property(program->connection, program->output, program->vrr);
        xcb_flush(program->connection);
        program->changed = false;
        program->phase = phaseGone;
        program->startNs = NowNs();
    }
    else if (program->phase == phaseGone && program->changed && First(context, &info) &&
             info.variableRefresh == mwin_unknown)
    {
        program->phase = phaseDone;
    }
    else if (NowNs() - program->startNs > DEADLINE_NS)
    {
        (void)printf("timed out in phase %d\n", (int)program->phase);
        program->timedOut = true;
        return mwin_frameStop;
    }
    else
    {
        struct timespec pause = {0, 1000000};
        // hygiene: yields between frames; the wait ends on a report, within the deadline
        (void)nanosleep(&pause, nullptr);
    }
    return program->phase == phaseDone ? mwin_frameStop : mwin_frameContinue;
}

// The mode a test sets on an output's CRTC, and the one it puts back.
typedef struct Mode
{
    xcb_randr_crtc_t crtc;
    xcb_randr_mode_t made;
    xcb_randr_mode_t old;
} Mode;

// Whether the X server carried out a request, printing its error where
// it did not.
static bool Done(xcb_connection_t* connection, xcb_void_cookie_t cookie)
{
    xcb_generic_error_t* error = xcb_request_check(connection, cookie);
    if (error != nullptr)
    {
        printf("X error %u (request %u.%u)\n", error->error_code, error->major_code,
               error->minor_code);
    }
    bool done = error == nullptr;
    free(error);
    return done;
}

static xcb_timestamp_t ConfigTime(xcb_connection_t* connection, xcb_window_t root)
{
    xcb_randr_get_screen_resources_current_reply_t* resources =
        xcb_randr_get_screen_resources_current_reply(
            connection, xcb_randr_get_screen_resources_current(connection, root), nullptr);
    xcb_timestamp_t time = resources != nullptr ? resources->config_timestamp : XCB_CURRENT_TIME;
    free(resources);
    return time;
}

static bool SetCrtc(xcb_connection_t* connection, xcb_window_t root, const Mode* mode,
                    xcb_randr_output_t output, xcb_randr_mode_t id)
{
    xcb_randr_set_crtc_config_reply_t* reply = xcb_randr_set_crtc_config_reply(
        connection,
        xcb_randr_set_crtc_config(connection, mode->crtc, XCB_CURRENT_TIME,
                                  ConfigTime(connection, root), 0, 0, id,
                                  XCB_RANDR_ROTATION_ROTATE_0, 1, &output),
        nullptr);
    bool set = reply != nullptr && reply->status == XCB_RANDR_SET_CONFIG_SUCCESS;
    free(reply);
    return set;
}

// Makes a mode of the current size with timings and sets it on the
// output's CRTC.
static bool SetTimedMode(xcb_connection_t* connection, xcb_window_t root, xcb_randr_output_t output,
                         Mode* modeOut)
{
    *modeOut = (Mode){0};
    xcb_randr_get_output_info_reply_t* info = xcb_randr_get_output_info_reply(
        connection, xcb_randr_get_output_info(connection, output, XCB_CURRENT_TIME), nullptr);
    xcb_randr_get_crtc_info_reply_t* crtc =
        info != nullptr && info->crtc != XCB_NONE
            ? xcb_randr_get_crtc_info_reply(
                  connection, xcb_randr_get_crtc_info(connection, info->crtc, XCB_CURRENT_TIME),
                  nullptr)
            : nullptr;
    static const char name[] = "maul-test-timed";
    xcb_randr_mode_info_t timing = {
        .width = crtc != nullptr ? crtc->width : 0,
        .height = crtc != nullptr ? crtc->height : 0,
        .dot_clock = DOT_CLOCK,
        .htotal = HTOTAL,
        .vtotal = VTOTAL,
        .name_len = sizeof(name) - 1,
    };
    xcb_randr_create_mode_reply_t* made =
        crtc != nullptr
            ? xcb_randr_create_mode_reply(
                  connection,
                  xcb_randr_create_mode(connection, root, timing, sizeof(name) - 1, name), nullptr)
            : nullptr;
    if (made != nullptr)
    {
        *modeOut = (Mode){.crtc = info->crtc, .made = made->mode, .old = crtc->mode};
        xcb_randr_add_output_mode(connection, output, made->mode);
    }
    free(made);
    free(crtc);
    free(info);
    return modeOut->made != XCB_NONE && SetCrtc(connection, root, modeOut, output, modeOut->made);
}

// The output of the X server's first monitor that has one, or none.
static xcb_randr_output_t FirstOutput(xcb_connection_t* connection, xcb_window_t root)
{
    xcb_randr_get_monitors_reply_t* reply = xcb_randr_get_monitors_reply(
        connection, xcb_randr_get_monitors(connection, root, 1), nullptr);
    xcb_randr_output_t output = XCB_NONE;
    if (reply != nullptr)
    {
        // A monitor another test set has no output: the first that has
        // one.
        xcb_randr_monitor_info_iterator_t it = xcb_randr_get_monitors_monitors_iterator(reply);
        for (; it.rem > 0 && output == XCB_NONE; xcb_randr_monitor_info_next(&it))
        {
            if (xcb_randr_monitor_info_outputs_length(it.data) > 0)
            {
                output = xcb_randr_monitor_info_outputs(it.data)[0];
            }
        }
    }
    free(reply);
    return output;
}

int main(void)
{
    DisplayRequired();
    unsetenv("WAYLAND_DISPLAY");
    xcb_connection_t* connection = DisplayConnect();
    xcb_randr_query_version_reply_t* version = xcb_randr_query_version_reply(
        connection, xcb_randr_query_version(connection, 1, 5), nullptr);
    // A server without RandR closes xcb's connection; one whose RandR
    // answers no version fails the test.
    if (version == nullptr &&
        xcb_connection_has_error(connection) != XCB_CONN_CLOSED_EXT_NOTSUPPORTED)
    {
        DisplayFail("RandR answered no version");
    }
    bool monitors =
        version != nullptr && (version->major_version > 1 || version->minor_version >= 5);
    free(version);
    const xcb_screen_t* screen =
        monitors ? xcb_setup_roots_iterator(xcb_get_setup(connection)).data : nullptr;
    xcb_randr_output_t output = monitors ? FirstOutput(connection, screen->root) : XCB_NONE;
    // An X server without RandR 1.5 or an output cannot run the test.
    if (output == XCB_NONE)
    {
        xcb_disconnect(connection);
        // hygiene: an X server without RandR 1.5 is a skip; CI's has it
        return 77;
    }
    static Program program;
    program = (Program){
        .connection = connection, .output = output, .vrr = Intern(connection, "vrr_capable")};
    xcb_atom_t edidAtom = Intern(connection, "EDID");
    uint8_t edid[256];
    MakeEdid(edid);
    xcb_randr_change_output_property(connection, output, edidAtom, XCB_ATOM_INTEGER, 8,
                                     XCB_PROP_MODE_REPLACE, sizeof(edid), edid);
    SetVrr(&program, 1);
    Mode mode;
    CHECK(SetTimedMode(connection, screen->root, output, &mode), "a timed mode set");
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success, "the program runs on the X server");
    CHECK(!program.timedOut, "every phase completes in time");
    CHECK(program.phase == phaseDone,
          "variable refresh turned off and the property deleted, each told as a change");
    // Properties and a mode a run left behind would trouble the next: the
    // fixture's X server keeps them, as it never resets.
    CHECK(Done(connection, xcb_randr_delete_output_property_checked(connection, output, edidAtom)),
          "the EDID deleted");
    // The last phase deleted vrr_capable; a run stopped before it did not.
    CHECK(program.phase >= phaseGone || Done(connection, xcb_randr_delete_output_property_checked(
                                                             connection, output, program.vrr)),
          "vrr_capable deleted");
    if (mode.made != XCB_NONE)
    {
        CHECK(SetCrtc(connection, screen->root, &mode, output, mode.old), "the mode put back");
        CHECK(Done(connection, xcb_randr_delete_output_mode_checked(connection, output, mode.made)),
              "the mode taken off the output");
        CHECK(Done(connection, xcb_randr_destroy_mode_checked(connection, mode.made)),
              "the mode destroyed");
    }
    xcb_disconnect(connection);
    return s_failures == 0 ? 0 : 1;
}
