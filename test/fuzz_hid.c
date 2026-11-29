// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Fuzzes a HID gamepad's numbering and the reading of its reports
// (hid_controls.c), which take what a device's descriptor and reports
// say through Windows' HID parser. The input is the device's button and
// value capabilities, of any page, usage range, size and logical range,
// then a script of reports: the buttons down, values of any bits for any
// control index, and raw inputs of any size and report count. The
// numbering must stay within the rooms measured for the capabilities,
// with each button once and in order; a report's buttons must be down exactly where their usage is
// among those down; every axis must read between -1 and 1, every hat one
// of its eight steps or centred; a raw input's reports must fit in its
// bytes and its count.

#include "fuzz_expect.h"
#include "hid_controls.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// The most capabilities of each kind the harness hands over.
#define CAPS 32

// Rooms for the most the capabilities can measure: every usage of the
// Button page, DirectInput's eight axes and three more for each value
// capability (its sliders, dials and wheels), and a hat for each.
#define ROOM_BUTTONS 65536
#define ROOM_AXES    (8 + 3 * CAPS)
#define ROOM_HATS    CAPS

static uint16_t s_usages[ROOM_BUTTONS];
static mwinHidValue s_axes[ROOM_AXES];
static mwinHidValue s_hats[ROOM_HATS];
static bool s_buttons[ROOM_BUTTONS];
static float s_values[ROOM_AXES];
static uint8_t s_hatBits[ROOM_HATS];

static const uint8_t* s_data;
static size_t s_size;

static uint8_t Byte(void)
{
    if (s_size == 0)
    {
        return 0;
    }
    s_size--;
    return *s_data++;
}

static uint16_t Word(void)
{
    uint16_t low = Byte();
    return (uint16_t)(low | (uint16_t)Byte() << 8);
}

static uint32_t Long(void)
{
    uint32_t low = Word();
    return low | (uint32_t)Word() << 16;
}

// A capability: the Generic Desktop page, the Button page or another, a
// usage range, and a size and logical range of any value.
static mwinHidCap NextCap(void)
{
    static const uint16_t pages[] = {MWIN_HID_PAGE_GENERIC, MWIN_HID_PAGE_BUTTON, 0xFF00};
    uint8_t shape = Byte();
    mwinHidCap cap = {.page = pages[shape % 3]};
    cap.first = Word();
    // Mostly a short range from the first usage, sometimes any.
    cap.last = (shape & 0x80) != 0 ? Word() : (uint16_t)(cap.first + (Byte() & 15));
    cap.bits = (shape & 0x40) != 0 ? Word() : (uint16_t)(Byte() & 63);
    cap.minimum = (int32_t)Long();
    cap.maximum = (int32_t)Long();
    return cap;
}

static bool IsStep(uint8_t bits)
{
    static const uint8_t steps[] = {0, 1, 3, 2, 6, 4, 12, 8, 9};
    return memchr(steps, bits, sizeof(steps)) != nullptr;
}

static void Check(const mwinHidControls* hid)
{
    const mwinPadControls* controls = &hid->controls;
    Expect(controls->buttonCount <= hid->rooms.buttons && controls->axisCount <= hid->rooms.axes &&
           controls->hatCount <= hid->rooms.hats);
    for (uint32_t i = controls->buttonCount; i < hid->rooms.buttons; i++)
    {
        Expect(!controls->buttons[i]);
    }
    for (uint32_t i = 0; i < controls->axisCount; i++)
    {
        float axis = controls->axes[i];
        Expect(isfinite(axis) && axis >= -1.0f && axis <= 1.0f);
    }
    for (uint32_t i = 0; i < controls->hatCount; i++)
    {
        Expect(IsStep(controls->hats[i]));
    }
}

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    s_data = data;
    s_size = size;
    mwinHidCap buttonCaps[CAPS];
    mwinHidCap valueCaps[CAPS];
    size_t buttons = Byte() % (CAPS + 1);
    for (size_t i = 0; i < buttons; i++)
    {
        buttonCaps[i] = NextCap();
    }
    size_t values = Byte() % (CAPS + 1);
    for (size_t i = 0; i < values; i++)
    {
        valueCaps[i] = NextCap();
    }
    mwinHidControls hid = {.buttons = s_usages, .axes = s_axes, .hats = s_hats};
    hid.rooms = mwinHidMeasure(buttonCaps, buttons, valueCaps, values);
    Expect(hid.rooms.buttons <= ROOM_BUTTONS && hid.rooms.axes <= ROOM_AXES &&
           hid.rooms.hats <= ROOM_HATS);
    memset(s_buttons, 0, sizeof(s_buttons));
    hid.controls.buttons = s_buttons;
    hid.controls.axes = s_values;
    hid.controls.hats = s_hatBits;
    mwinHidAddButtons(&hid, buttonCaps, buttons);
    mwinHidAddValues(&hid, valueCaps, values);
    // Each button once, in order.
    for (uint32_t i = 1; i < hid.controls.buttonCount; i++)
    {
        Expect(hid.buttons[i - 1] < hid.buttons[i]);
    }
    Check(&hid);
    while (s_size > 0)
    {
        uint8_t op = Byte();
        switch (op % 3)
        {
        case 0:
        {
            // More down than the numbering holds, as a report can list.
            uint16_t down[UINT8_MAX];
            size_t count = Byte();
            for (size_t i = 0; i < count; i++)
            {
                down[i] = (op & 0x80) != 0 ? Word() : (uint16_t)(Byte() % 72);
            }
            mwinHidSetButtons(&hid, down, count);
            for (uint32_t b = 0; b < hid.controls.buttonCount; b++)
            {
                bool listed = false;
                for (size_t i = 0; i < count; i++)
                {
                    listed = listed || down[i] == hid.buttons[b];
                }
                ExpectEqual(hid.controls.buttons[b], listed);
            }
            break;
        }
        case 1:
        {
            uint32_t index = Byte();
            mwinHidSetValue(&hid, index, Long());
            break;
        }
        default:
        {
            size_t bytes = Long();
            uint32_t count = Long();
            uint32_t each = (op & 0x80) != 0 ? Long() : Byte();
            uint32_t reports = mwinHidReports(bytes, count, each);
            Expect(reports <= count && (uint64_t)reports * each <= bytes);
            break;
        }
        }
        Check(&hid);
    }
    return 0;
}
