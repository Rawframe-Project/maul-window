// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A HID gamepad's controls and reports as plain values (hid_controls.h),
// on Linux and Windows:
// - the rooms a device's capabilities need, a page's distinct usages at
//   most;
// - the Button page's usages in order, each once, a hundred of them,
//   other pages left out;
// - the axes from X in usage order whatever the descriptor's, then two
//   sliders, dials or wheels, then a third after them, the hats apart;
// - a range whose maximum reads below its minimum as its bits' unsigned
//   range;
// - a report's buttons down, unknown usages and repeats among them; a
//   signed axis from its bits; a hat's eight steps and a value outside
//   its range centred; ranges as wide as 32 bits;
// - an index past the controls read as nothing;
// - how many reports a raw input holds: as many as fit, never more than
//   it counts, and none of size 0;
// - thousands of capabilities, each over its whole page, numbered in a
//   time that does not grow with a range's size.

#include "hid_controls.h"
#include "test_harness.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

static bool Near(float a, float b)
{
    return fabsf(a - b) < 1e-5f;
}

static mwinHidCap Cap(uint16_t page, uint16_t first, uint16_t last, uint16_t bits, int32_t minimum,
                      int32_t maximum)
{
    return (mwinHidCap){page, first, last, bits, minimum, maximum};
}

// Rooms for a test's controls, as large as any test needs.
typedef struct Rooms
{
    uint16_t usages[128];
    mwinHidValue axes[16];
    mwinHidValue hats[4];
    bool buttons[128];
    float values[16];
    uint8_t hatBits[4];
} Rooms;

// Controls in rooms measured for these capabilities, as a backend lays
// them out.
static mwinHidControls Controls(Rooms* rooms, const mwinHidCap* caps, size_t count)
{
    *rooms = (Rooms){0};
    mwinHidControls hid = {.buttons = rooms->usages, .axes = rooms->axes, .hats = rooms->hats};
    hid.rooms = mwinHidMeasure(caps, count, caps, count);
    CHECK(hid.rooms.buttons <= 128 && hid.rooms.axes <= 16 && hid.rooms.hats <= 4,
          "rooms within the test's");
    hid.controls.buttons = rooms->buttons;
    hid.controls.axes = rooms->values;
    hid.controls.hats = rooms->hatBits;
    return hid;
}

static void TestMeasure(void)
{
    const mwinHidCap caps[] = {
        Cap(MWIN_HID_PAGE_BUTTON, 1, 10, 1, 0, 1),
        Cap(MWIN_HID_PAGE_BUTTON, 5, 5, 1, 0, 1),
        Cap(MWIN_HID_PAGE_GENERIC, 0x30, 0x39, 8, 0, 255),
        Cap(MWIN_HID_PAGE_GENERIC, 0x36, 0x36, 8, 0, 255),
        Cap(MWIN_HID_PAGE_GENERIC, 0x39, 0x39, 4, 0, 7),
        Cap(0xFF00, 0x36, 0x39, 8, 0, 255),
    };
    mwinHidRooms rooms = mwinHidMeasure(caps, 6, caps, 6);
    CHECK(rooms.buttons == 11 && rooms.axes == 8 + 4 && rooms.hats == 2,
          "rooms for every usage the capabilities name, DirectInput's eight axes always");
    const mwinHidCap all[] = {
        Cap(MWIN_HID_PAGE_BUTTON, 0, UINT16_MAX, 1, 0, 1),
        Cap(MWIN_HID_PAGE_BUTTON, 0, UINT16_MAX, 1, 0, 1),
        Cap(MWIN_HID_PAGE_BUTTON, 9, 1, 1, 0, 1),
    };
    CHECK(mwinHidMeasure(all, 3, nullptr, 0).buttons == 65536,
          "a page's distinct usages at most, and a backwards range none");
}

static void TestButtons(void)
{
    Rooms rooms;
    const mwinHidCap caps[] = {
        Cap(MWIN_HID_PAGE_BUTTON, 3, 3, 1, 0, 1),
        Cap(MWIN_HID_PAGE_BUTTON, 1, 2, 1, 0, 1),
        Cap(MWIN_HID_PAGE_GENERIC, 0x30, 0x30, 8, 0, 255),
        Cap(MWIN_HID_PAGE_BUTTON, 2, 2, 1, 0, 1),
    };
    mwinHidControls hid = Controls(&rooms, caps, 4);
    mwinHidAddButtons(&hid, caps, 4);
    CHECK(hid.controls.buttonCount == 3 && hid.buttons[0] == 1 && hid.buttons[1] == 2 &&
              hid.buttons[2] == 3,
          "the Button page's usages in order, each once, other pages left out");

    const uint16_t down[] = {3, 9, 1, 3};
    mwinHidSetButtons(&hid, down, 4);
    CHECK(hid.controls.buttons[0] && !hid.controls.buttons[1] && hid.controls.buttons[2],
          "a report's buttons down, an unknown usage and a repeat among them");
    mwinHidSetButtons(&hid, down, 0);
    CHECK(!hid.controls.buttons[0] && !hid.controls.buttons[2], "a report of none up");

    Rooms manyRooms;
    const mwinHidCap range = Cap(MWIN_HID_PAGE_BUTTON, 1, 100, 1, 0, 1);
    mwinHidControls many = Controls(&manyRooms, &range, 1);
    mwinHidAddButtons(&many, &range, 1);
    const uint16_t last = 100;
    mwinHidSetButtons(&many, &last, 1);
    CHECK(many.controls.buttonCount == 100 && many.buttons[99] == 100 &&
              many.controls.buttons[99] && !many.controls.buttons[98],
          "a hundred buttons, every one numbered and read");
}

static void TestValues(void)
{
    Rooms rooms;
    // In the descriptor's order: X, Y, Z, Rz, a hat, Rx, Ry, a vendor's,
    // a slider, a dial, a wheel; the wheel is a third slider.
    const mwinHidCap caps[] = {
        Cap(MWIN_HID_PAGE_GENERIC, 0x30, 0x32, 8, 0, 255),
        Cap(MWIN_HID_PAGE_GENERIC, 0x35, 0x35, 8, -128, 127),
        Cap(MWIN_HID_PAGE_GENERIC, 0x39, 0x39, 4, 0, 7),
        Cap(MWIN_HID_PAGE_GENERIC, 0x33, 0x34, 8, 0, 255),
        Cap(0xFF00, 0x20, 0x20, 8, 0, 255),
        Cap(MWIN_HID_PAGE_GENERIC, 0x36, 0x38, 8, 0, -1),
    };
    mwinHidControls hid = Controls(&rooms, caps, 6);
    mwinHidAddValues(&hid, caps, 6);
    static const uint16_t order[] = {0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38};
    bool ordered = hid.controls.axisCount == 9;
    for (int i = 0; ordered && i < 9; i++)
    {
        ordered = hid.axes[i].usage == order[i];
    }
    CHECK(ordered && hid.controls.hatCount == 1 && hid.hats[0].usage == 0x39,
          "the axes from X in usage order, two sliders, then the third after them, the hat "
          "apart");
    CHECK(hid.axes[6].minimum == 0 && hid.axes[6].maximum == 255,
          "a range whose maximum reads below its minimum as its bits' unsigned range");

    mwinHidSetValue(&hid, 0, 255);
    mwinHidSetValue(&hid, 1, 0);
    mwinHidSetValue(&hid, 5, 0x80);
    float rz = hid.controls.axes[5];
    mwinHidSetValue(&hid, 5, 0x7F);
    CHECK(Near(hid.controls.axes[0], 1.0f) && Near(hid.controls.axes[1], -1.0f) &&
              Near(rz, -1.0f) && Near(hid.controls.axes[5], 1.0f),
          "axes over their ranges, a signed one from its bits");

    static const uint8_t steps[8] = {1, 3, 2, 6, 4, 12, 8, 9};
    bool stepped = true;
    for (uint32_t value = 0; value < 8; value++)
    {
        mwinHidSetValue(&hid, 9, value);
        stepped = stepped && hid.controls.hats[0] == steps[value];
    }
    mwinHidSetValue(&hid, 9, 8);
    CHECK(stepped && hid.controls.hats[0] == 0,
          "a hat's eight steps clockwise from up, and a value outside its range centred");

    Rooms before = rooms;
    mwinHidSetValue(&hid, 10, 1);
    mwinHidSetValue(&hid, UINT32_MAX, 1);
    CHECK(memcmp(&before, &rooms, sizeof(rooms)) == 0,
          "an index past the controls read as nothing");
}

// Ranges as wide as 32 bits.
static void TestWide(void)
{
    Rooms rooms;
    const mwinHidCap caps[] = {
        Cap(MWIN_HID_PAGE_GENERIC, 0x30, 0x30, 32, INT32_MIN, INT32_MAX),
        Cap(MWIN_HID_PAGE_GENERIC, 0x39, 0x39, 32, INT32_MIN, INT32_MAX),
    };
    mwinHidControls hid = Controls(&rooms, caps, 2);
    mwinHidAddValues(&hid, caps, 2);
    mwinHidSetValue(&hid, 0, (uint32_t)INT32_MIN);
    float least = hid.controls.axes[0];
    mwinHidSetValue(&hid, 0, (uint32_t)INT32_MAX);
    CHECK(Near(least, -1.0f) && Near(hid.controls.axes[0], 1.0f),
          "an axis whose range spans 32 bits");
    mwinHidSetValue(&hid, 1, 0);
    uint8_t middle = hid.controls.hats[0];
    mwinHidSetValue(&hid, 1, (uint32_t)INT32_MIN);
    uint8_t first = hid.controls.hats[0];
    mwinHidSetValue(&hid, 1, (uint32_t)INT32_MAX);
    CHECK(middle == 4 && first == 1 && hid.controls.hats[0] == 9,
          "a hat whose range spans 32 bits: down at its middle, up and up-left at its ends");
}

// A device's ranges as wide as a page, as in fuzz_hid's seed
// finding-wide-button-range (a Button page range from 0x026F to 0xFF00):
// 2048 Button page capabilities and 2048 Generic Desktop ones, each over
// the whole page, numbered without walking a range usage by usage.
#define WIDE_CAPS 4096
static mwinHidCap s_wideCaps[WIDE_CAPS];
static uint16_t s_wideUsages[65536];
static bool s_wideButtons[65536];
static mwinHidValue s_wideAxes[8 + 3 * WIDE_CAPS / 2];
static float s_wideValues[8 + 3 * WIDE_CAPS / 2];
static mwinHidValue s_wideHats[WIDE_CAPS / 2];
static uint8_t s_wideHatBits[WIDE_CAPS / 2];

static void TestWholePages(void)
{
    for (size_t i = 0; i < WIDE_CAPS; i++)
    {
        s_wideCaps[i] = i % 2 == 0 ? Cap(MWIN_HID_PAGE_BUTTON, 0, UINT16_MAX, 1, 0, 1)
                                   : Cap(MWIN_HID_PAGE_GENERIC, 0, UINT16_MAX, 8, 0, 255);
    }
    mwinHidControls hid = {.buttons = s_wideUsages, .axes = s_wideAxes, .hats = s_wideHats};
    hid.rooms = mwinHidMeasure(s_wideCaps, WIDE_CAPS, s_wideCaps, WIDE_CAPS);
    CHECK(hid.rooms.buttons == 65536 && hid.rooms.axes == 8 + 3 * WIDE_CAPS / 2 &&
              hid.rooms.hats == WIDE_CAPS / 2,
          "every capability over its page measured: the page's usages, three axes and a hat each");
    hid.controls.buttons = s_wideButtons;
    hid.controls.axes = s_wideValues;
    hid.controls.hats = s_wideHatBits;
    mwinHidAddButtons(&hid, s_wideCaps, WIDE_CAPS);
    bool ordered = hid.controls.buttonCount == 65536;
    for (uint32_t i = 0; ordered && i < hid.controls.buttonCount; i++)
    {
        ordered = s_wideUsages[i] == i;
    }
    CHECK(ordered, "every usage of the Button page numbered in order, each once");
    mwinHidAddValues(&hid, s_wideCaps, WIDE_CAPS);
    CHECK(hid.controls.axisCount == 8 + 3 * WIDE_CAPS / 2 - 2 &&
              hid.controls.hatCount == WIDE_CAPS / 2,
          "six axes, then the sliders, dials and wheels of every capability, and a hat each");
}

static void TestReports(void)
{
    CHECK(mwinHidReports(100, 3, 10) == 3 && mwinHidReports(25, 3, 10) == 2 &&
              mwinHidReports(9, 3, 10) == 0,
          "as many reports as fit, never more than the input counts");
    CHECK(mwinHidReports(100, 5, 0) == 0 && mwinHidReports(0, 5, 0) == 0, "none of size 0");
    CHECK(mwinHidReports(SIZE_MAX, UINT32_MAX, 1) == UINT32_MAX,
          "the most an input counts, when they fit");
}

int main(void)
{
    TestMeasure();
    TestButtons();
    TestValues();
    TestWide();
    TestWholePages();
    TestReports();
    return s_failures == 0 ? 0 : 1;
}
