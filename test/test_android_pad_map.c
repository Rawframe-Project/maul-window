// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// An Android gamepad's controls turned into records (android_pad_map.h),
// on any platform, posted for gamepads of the test backend: a known
// gamepad's layout (the right stick on Z and RZ, the triggers on
// LTRIGGER and RTRIGGER, a hat), a Linux gamepad's generic one (the
// right stick on RX and RY, the triggers on Z and RZ from -1..1 to
// 0..1, at rest until Android's first 0 moves), BRAKE and GAS as
// triggers, triggers from the L2 and R2 keys, the buttons by place (X
// west, Y north, Back as select, Menu as start), a raw joystick's
// buttons numbered among the keys it has and its axes with Android's
// values; and the edges: a hat as the first axes or half way, a trigger
// with no range, DPAD_UP as button 0, a raw gamepad's keys past 32;
// every key a mapped gamepad names, each pressed and let go alone, as
// its button or as none; the keys told as a gamepad's from others; a
// layout of more axes than it holds cut to them; under a context limit
// of 64 axes, a raw gamepad of every axis id Android has, all kept; and
// the values repaired: NaN reads nothing, a mapped stick or trigger past
// its range or infinite is held to it, and a raw value to -1..1.

#include "android_pad_map.h"
#include "test_program.h"

#include <math.h>

// Android's axes and keys the layouts are described with.
enum
{
    AXIS_X = 0,
    AXIS_Y = 1,
    AXIS_Z = 11,
    AXIS_RX = 12,
    AXIS_RY = 13,
    AXIS_RZ = 14,
    AXIS_HAT_X = 15,
    AXIS_HAT_Y = 16,
    AXIS_LTRIGGER = 17,
    AXIS_RTRIGGER = 18,
    AXIS_GAS = 22,
    AXIS_BRAKE = 23,
    KEY_BACK = 4,
    KEY_DPAD_UP = 19,
    KEY_DPAD_DOWN = 20,
    KEY_DPAD_LEFT = 21,
    KEY_DPAD_RIGHT = 22,
    KEY_DPAD_CENTER = 23,
    KEY_A = 29,
    KEY_ENTER = 66,
    KEY_MENU = 82,
    KEY_BUTTON_A = 96,
    KEY_BUTTON_B = 97,
    KEY_BUTTON_C = 98,
    KEY_BUTTON_X = 99,
    KEY_BUTTON_Y = 100,
    KEY_BUTTON_Z = 101,
    KEY_BUTTON_L1 = 102,
    KEY_BUTTON_R1 = 103,
    KEY_BUTTON_L2 = 104,
    KEY_BUTTON_THUMBL = 106,
    KEY_BUTTON_THUMBR = 107,
    KEY_BUTTON_START = 108,
    KEY_BUTTON_SELECT = 109,
    KEY_BUTTON_MODE = 110,
    KEY_BUTTON_1 = 188,
    KEY_BUTTON_16 = 203,
};

static uint64_t s_timeNs = 1000000000u;

// The bit of a key in a layout.
static uint64_t KeyBit(int32_t keyCode)
{
    for (uint32_t i = 0; i < MWIN_ANDROID_PAD_KEYS; i++)
    {
        if (mwinAndroidPadKeys[i] == keyCode)
        {
            return 1ull << i;
        }
    }
    return 0;
}

// A layout of keys and axes, each axis -1..1 but triggers 0..1, as
// Android normalizes them; its gamepad added to the core.
static mwinAndroidPadLayout Layout(mwinContext* context, uint64_t keys, const int32_t* axes,
                                   uint32_t count, uint32_t* slotOut)
{
    mwinAndroidPadLayout layout = {.keys = keys, .axisCount = count};
    for (uint32_t i = 0; i < count; i++)
    {
        bool trigger = axes[i] == AXIS_LTRIGGER || axes[i] == AXIS_RTRIGGER ||
                       axes[i] == AXIS_GAS || axes[i] == AXIS_BRAKE;
        layout.axes[i] = axes[i];
        layout.min[i] = trigger ? 0.0f : -1.0f;
        layout.max[i] = 1.0f;
    }
    mwinGamepadInfo info = {.battery = -1};
    mwinAndroidPadLayoutOf(&layout, &info);
    int32_t slot = mwinAddGamepad(context, &info, s_timeNs);
    CHECK(slot >= 0, "a gamepad slot for the layout");
    *slotOut = slot >= 0 ? (uint32_t)slot : 0;
    return layout;
}

static mwinGamepadState StateOf(mwinContext* context, uint32_t slot)
{
    mwinGamepadState state = {0};
    (void)mwinGamepad_GetState(context, mwinGamepadIdOf(context, slot), &state);
    return state;
}

static void CheckKnown(Program* program, mwinContext* context)
{
    static const int32_t axes[] = {AXIS_X,     AXIS_Y,     AXIS_Z,        AXIS_RZ,
                                   AXIS_HAT_X, AXIS_HAT_Y, AXIS_LTRIGGER, AXIS_RTRIGGER};
    uint32_t slot = 0;
    uint64_t keys = KeyBit(KEY_BUTTON_A) | KeyBit(KEY_BUTTON_X) | KeyBit(KEY_BUTTON_Y);
    mwinAndroidPadLayout layout = Layout(context, keys, axes, 8, &slot);
    CHECK(layout.mapped && !layout.keyTriggers, "a known gamepad is mapped, analog triggers");
    const float values[] = {0.5f, -1.0f, -0.25f, 1.0f, -1.0f, 1.0f, 1.0f, 0.5f};
    mwinAndroidPadAxes(context, slot, &layout, values, s_timeNs);
    mwinAndroidPadKey(context, slot, &layout, KEY_BUTTON_X, true, s_timeNs);
    mwinAndroidPadKey(context, slot, &layout, KEY_BUTTON_Y, true, s_timeNs);
    mwinAndroidPadKey(context, slot, &layout, KEY_BACK, true, s_timeNs);
    mwinAndroidPadKey(context, slot, &layout, KEY_MENU, true, s_timeNs);
    mwinGamepadState state = StateOf(context, slot);
    CHECK(state.axes[mwin_padStickLeftX] == 0.5f && state.axes[mwin_padStickLeftY] == -1.0f,
          "the left stick on X and Y");
    CHECK(state.axes[mwin_padStickRightX] == -0.25f && state.axes[mwin_padStickRightY] == 1.0f,
          "the right stick on Z and RZ");
    CHECK(state.axes[mwin_padTriggerLeft] == 1.0f && state.axes[mwin_padTriggerRight] == 0.5f,
          "the triggers on LTRIGGER and RTRIGGER");
    uint32_t pressed = 1u << mwin_padDpadLeft | 1u << mwin_padDpadDown | 1u << mwin_padFaceWest |
                       1u << mwin_padFaceNorth | 1u << mwin_padSelect | 1u << mwin_padStart;
    CHECK(state.buttons == pressed,
          "the hat as the dpad; X west, Y north, Back as select, Menu as start");
    mwinAndroidPadKey(context, slot, &layout, KEY_BUTTON_L2, true, s_timeNs);
    CHECK(StateOf(context, slot).axes[mwin_padTriggerLeft] == 1.0f &&
              StateOf(context, slot).buttons == pressed,
          "L2 beside an analog trigger left alone");
    Drain(program, context);
}

static void CheckGeneric(Program* program, mwinContext* context)
{
    static const int32_t axes[] = {AXIS_X, AXIS_Y, AXIS_Z, AXIS_RX, AXIS_RY, AXIS_RZ};
    uint32_t slot = 0;
    mwinAndroidPadLayout layout = Layout(context, KeyBit(KEY_BUTTON_A), axes, 6, &slot);
    const float values[] = {0.0f, 0.0f, -1.0f, 0.75f, -0.5f, 0.0f};
    mwinAndroidPadAxes(context, slot, &layout, values, s_timeNs);
    mwinGamepadState state = StateOf(context, slot);
    CHECK(state.axes[mwin_padStickRightX] == 0.75f && state.axes[mwin_padStickRightY] == -0.5f,
          "a generic gamepad's right stick on RX and RY");
    CHECK(state.axes[mwin_padTriggerLeft] == 0.0f && state.axes[mwin_padTriggerRight] == 0.0f,
          "its triggers on Z and RZ, from -1..1 to 0..1; RZ at Android's first 0 at rest");
    const float pressed[] = {0.0f, 0.0f, -1.0f, 0.75f, -0.5f, 0.5f};
    mwinAndroidPadAxes(context, slot, &layout, pressed, s_timeNs);
    CHECK(StateOf(context, slot).axes[mwin_padTriggerRight] == 0.75f, "RZ moved: 0.5 is 0.75");
    mwinAndroidPadAxes(context, slot, &layout, values, s_timeNs);
    CHECK(StateOf(context, slot).axes[mwin_padTriggerRight] == 0.5f,
          "once moved, 0 is the middle of its travel");
    Drain(program, context);
}

static void CheckTriggers(Program* program, mwinContext* context)
{
    static const int32_t pedals[] = {AXIS_X, AXIS_Y, AXIS_Z, AXIS_RZ, AXIS_GAS, AXIS_BRAKE};
    uint32_t slot = 0;
    mwinAndroidPadLayout layout = Layout(context, KeyBit(KEY_BUTTON_A), pedals, 6, &slot);
    const float values[] = {0.0f, 0.0f, 0.0f, 0.0f, 0.25f, 1.0f};
    mwinAndroidPadAxes(context, slot, &layout, values, s_timeNs);
    mwinGamepadState state = StateOf(context, slot);
    CHECK(state.axes[mwin_padTriggerLeft] == 1.0f && state.axes[mwin_padTriggerRight] == 0.25f,
          "BRAKE and GAS as the left and right triggers");
    static const int32_t sticks[] = {AXIS_X, AXIS_Y, AXIS_Z, AXIS_RZ};
    layout = Layout(context, KeyBit(KEY_BUTTON_A) | KeyBit(KEY_BUTTON_L2), sticks, 4, &slot);
    CHECK(layout.keyTriggers, "no trigger axes: the L2 and R2 keys");
    mwinAndroidPadKey(context, slot, &layout, KEY_BUTTON_L2, true, s_timeNs);
    CHECK(StateOf(context, slot).axes[mwin_padTriggerLeft] == 1.0f &&
              StateOf(context, slot).buttons == 0,
          "L2 pressed as the left trigger at 1");
    mwinAndroidPadKey(context, slot, &layout, KEY_BUTTON_L2, false, s_timeNs);
    CHECK(StateOf(context, slot).axes[mwin_padTriggerLeft] == 0.0f, "and let go at 0");
    Drain(program, context);
}

static void CheckRaw(Program* program, mwinContext* context)
{
    static const int32_t axes[] = {AXIS_X, AXIS_Y, AXIS_HAT_X};
    uint64_t keys = KeyBit(KEY_BUTTON_1) | KeyBit(KEY_BUTTON_1 + 1) | KeyBit(KEY_BUTTON_1 + 2) |
                    KeyBit(KEY_BUTTON_1 + 5);
    uint32_t slot = 0;
    mwinAndroidPadLayout layout = Layout(context, keys, axes, 3, &slot);
    mwinGamepadInfo info = {0};
    (void)mwinGamepad_GetInfo(context, mwinGamepadIdOf(context, slot), &info);
    CHECK(!layout.mapped && !info.mapped && info.rawButtonCount == 4 && info.rawAxisCount == 3,
          "no south face button: raw, with its buttons and axes counted");
    Drain(program, context);
    mwinAndroidPadKey(context, slot, &layout, KEY_BUTTON_1 + 5, true, s_timeNs);
    mwinAndroidPadKey(context, slot, &layout, KEY_BUTTON_1 + 3, true, s_timeNs);
    mwinAndroidPadKey(context, slot, &layout, KEY_BUTTON_1, true, s_timeNs);
    mwinAndroidPadKey(context, slot, &layout, KEY_BUTTON_1 + 1, true, s_timeNs);
    const float values[] = {0.25f, -0.5f, 1.0f};
    mwinAndroidPadAxes(context, slot, &layout, values, s_timeNs);
    Drain(program, context);
    bool raw = true;
    for (int i = 0; i < 3; i++)
    {
        raw = raw && program->events[i].kind == mwin_eventGamepadButtonDown &&
              program->events[i].data.gamepadButton.raw;
    }
    CHECK(program->eventCount == 6 && raw && program->events[0].data.gamepadButton.button == 3 &&
              program->events[1].data.gamepadButton.button == 0 &&
              program->events[2].data.gamepadButton.button == 1,
          "BUTTON_6, the fourth key it has, as raw button 3, BUTTON_1 as 0 and BUTTON_2 as 1; "
          "a key it lacks left out");
    float rawAxes[3] = {0};
    size_t count = 0;
    CHECK(mwinGamepad_GetRawAxes(context, mwinGamepadIdOf(context, slot), rawAxes, 3, &count) ==
                  mwin_success &&
              count == 3 && rawAxes[0] == 0.25f && rawAxes[1] == -0.5f && rawAxes[2] == 1.0f,
          "its axes in order, with Android's values");
}

// The edges: a hat as the first axes, a hat half way pressing nothing, a
// trigger with no range at rest, DPAD_UP as button 0; and a raw
// gamepad of every key but A, its keys past 32 kept.
static void CheckEdges(Program* program, mwinContext* context)
{
    static const int32_t axes[] = {AXIS_HAT_X, AXIS_HAT_Y,    AXIS_X,
                                   AXIS_Y,     AXIS_LTRIGGER, AXIS_RTRIGGER};
    uint32_t slot = 0;
    mwinAndroidPadLayout layout = Layout(context, KeyBit(KEY_BUTTON_A), axes, 6, &slot);
    layout.max[5] = 0.0f;
    mwinAndroidPadKey(context, slot, &layout, KEY_BUTTON_A, true, s_timeNs);
    const float half[] = {-0.5f, -0.5f, 0.0f, 0.0f, 0.25f, 0.0f};
    mwinAndroidPadAxes(context, slot, &layout, half, s_timeNs);
    uint32_t south = 1u << mwin_padFaceSouth;
    mwinGamepadState state = StateOf(context, slot);
    bool still = state.buttons == south;
    const float otherHalf[] = {0.5f, 0.5f, 0.0f, 0.0f, 0.25f, 0.0f};
    mwinAndroidPadAxes(context, slot, &layout, otherHalf, s_timeNs);
    CHECK(still && StateOf(context, slot).buttons == south,
          "A as the south face; a hat half way either way presses nothing");
    CHECK(state.axes[mwin_padTriggerLeft] == 0.25f && state.axes[mwin_padTriggerRight] == 0.0f,
          "a trigger with no range at rest");
    const float full[] = {1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    mwinAndroidPadAxes(context, slot, &layout, full, s_timeNs);
    CHECK(StateOf(context, slot).buttons ==
              (south | 1u << mwin_padDpadRight | 1u << mwin_padDpadDown),
          "a hat as the first axes pressed");
    // No hat: the key's press is not taken back by the hat's samples.
    layout = Layout(context, KeyBit(KEY_BUTTON_A), &axes[2], 2, &slot);
    mwinAndroidPadKey(context, slot, &layout, KEY_DPAD_UP, true, s_timeNs);
    CHECK(StateOf(context, slot).buttons == 1u << mwin_padDpadUp, "DPAD_UP as button 0");
    // Every key but A: 36, the 32nd and 33rd at the table's 32 and 33.
    uint64_t keys = ((1ull << MWIN_ANDROID_PAD_KEYS) - 1u) & ~KeyBit(KEY_BUTTON_A);
    layout = Layout(context, keys, axes, 2, &slot);
    mwinGamepadInfo info = {0};
    (void)mwinGamepad_GetInfo(context, mwinGamepadIdOf(context, slot), &info);
    Drain(program, context);
    mwinAndroidPadKey(context, slot, &layout, mwinAndroidPadKeys[33], true, s_timeNs);
    mwinAndroidPadKey(context, slot, &layout, mwinAndroidPadKeys[32], true, s_timeNs);
    Drain(program, context);
    CHECK(info.rawButtonCount == MWIN_ANDROID_PAD_KEYS - 1 && program->eventCount == 2 &&
              program->events[0].data.gamepadButton.button == 32 &&
              program->events[1].data.gamepadButton.button == 31,
          "a raw gamepad of 36 keys: the 33rd as button 32, the 32nd as 31");
}

// Every key a mapped gamepad names, by Android's key codes, pressed and
// let go alone: its button, or none for a key of no place.
static void CheckButtons(Program* program, mwinContext* context)
{
    static const struct
    {
        int32_t key;
        int32_t button;
    } s_keys[] = {
        {KEY_BUTTON_A, mwin_padFaceSouth},
        {KEY_BUTTON_B, mwin_padFaceEast},
        {KEY_BUTTON_X, mwin_padFaceWest},
        {KEY_BUTTON_Y, mwin_padFaceNorth},
        {KEY_BUTTON_L1, mwin_padShoulderLeft},
        {KEY_BUTTON_R1, mwin_padShoulderRight},
        {KEY_BUTTON_THUMBL, mwin_padStickLeft},
        {KEY_BUTTON_THUMBR, mwin_padStickRight},
        {KEY_BUTTON_START, mwin_padStart},
        {KEY_MENU, mwin_padStart},
        {KEY_BUTTON_SELECT, mwin_padSelect},
        {KEY_BACK, mwin_padSelect},
        {KEY_BUTTON_MODE, mwin_padGuide},
        {KEY_DPAD_UP, mwin_padDpadUp},
        {KEY_DPAD_DOWN, mwin_padDpadDown},
        {KEY_DPAD_LEFT, mwin_padDpadLeft},
        {KEY_DPAD_RIGHT, mwin_padDpadRight},
        {KEY_BUTTON_C, -1},
        {KEY_BUTTON_Z, -1},
        {KEY_BUTTON_1, -1},
    };
    static const int32_t axes[] = {AXIS_X, AXIS_Y};
    uint32_t slot = 0;
    mwinAndroidPadLayout layout = Layout(context, KeyBit(KEY_BUTTON_A), axes, 2, &slot);
    bool each = true;
    for (size_t i = 0; i < sizeof(s_keys) / sizeof(s_keys[0]); i++)
    {
        uint32_t wanted = s_keys[i].button >= 0 ? 1u << s_keys[i].button : 0;
        mwinAndroidPadKey(context, slot, &layout, s_keys[i].key, true, s_timeNs);
        bool down = StateOf(context, slot).buttons == wanted;
        mwinAndroidPadKey(context, slot, &layout, s_keys[i].key, false, s_timeNs);
        each = each && down && StateOf(context, slot).buttons == 0;
    }
    CHECK(each, "each key of a mapped gamepad as its button, C, Z and BUTTON_1 as none");
    Drain(program, context);
}

// The keys of Android's gamepads told from a keyboard's, and a layout
// of more axes than it holds cut to them.
static void CheckKeysAndAxes(void)
{
    CHECK(mwinAndroidIsPadKey(KEY_BUTTON_A) && mwinAndroidIsPadKey(KEY_BUTTON_L2) &&
              mwinAndroidIsPadKey(KEY_BUTTON_16) && mwinAndroidIsPadKey(KEY_DPAD_RIGHT) &&
              mwinAndroidIsPadKey(KEY_BACK) && mwinAndroidIsPadKey(KEY_MENU),
          "a gamepad's keys, BUTTON_A to BUTTON_16, the dpad, Back and Menu");
    CHECK(!mwinAndroidIsPadKey(KEY_A) && !mwinAndroidIsPadKey(KEY_ENTER) &&
              !mwinAndroidIsPadKey(KEY_DPAD_CENTER) && !mwinAndroidIsPadKey(KEY_BUTTON_16 + 1) &&
              !mwinAndroidIsPadKey(0),
          "a keyboard's A and Enter, the dpad's center and a key past BUTTON_16 are not");
    mwinAndroidPadLayout layout = {.axisCount = MWIN_ANDROID_PAD_AXES + 1};
    mwinGamepadInfo info = {.battery = -1};
    mwinAndroidPadLayoutOf(&layout, &info);
    CHECK(layout.axisCount == MWIN_ANDROID_PAD_AXES && info.rawAxisCount == MWIN_ANDROID_PAD_AXES,
          "a layout of 65 axes cut to the 64 it holds");
}

// A raw gamepad of all 64 axis ids, its last read.
static void CheckAllAxes(Program* program, mwinContext* context)
{
    int32_t axes[MWIN_ANDROID_PAD_AXES];
    float values[MWIN_ANDROID_PAD_AXES] = {0};
    for (int32_t i = 0; i < MWIN_ANDROID_PAD_AXES; i++)
    {
        axes[i] = i;
    }
    uint32_t slot = 0;
    mwinAndroidPadLayout layout = Layout(context, 0, axes, MWIN_ANDROID_PAD_AXES, &slot);
    mwinGamepadId id = mwinGamepadIdOf(context, slot);
    mwinGamepadInfo info = {0};
    (void)mwinGamepad_GetInfo(context, id, &info);
    values[MWIN_ANDROID_PAD_AXES - 1] = 0.5f;
    mwinAndroidPadAxes(context, slot, &layout, values, s_timeNs);
    Drain(program, context);
    float raw[MWIN_ANDROID_PAD_AXES] = {0};
    size_t count = 0;
    CHECK(info.rawAxisCount == MWIN_ANDROID_PAD_AXES &&
              mwinGamepad_GetRawAxes(context, id, raw, MWIN_ANDROID_PAD_AXES, &count) ==
                  mwin_success &&
              count == MWIN_ANDROID_PAD_AXES && raw[MWIN_ANDROID_PAD_AXES - 1] == 0.5f,
          "a raw gamepad of all 64 axis ids: every one kept, the last read");
}

// In a program of its own: the others take every gamepad slot.
static void ButtonsStep(Program* program, mwinContext* context, int step)
{
    if (step == 0)
    {
        CheckButtons(program, context);
        CheckKeysAndAxes();
        program->done = true;
    }
}

static void AllAxesStep(Program* program, mwinContext* context, int step)
{
    if (step == 0)
    {
        CheckAllAxes(program, context);
        program->done = true;
    }
}

// The values another process hands over repaired.
static void CheckRepaired(Program* program, mwinContext* context)
{
    static const int32_t axes[] = {AXIS_X,     AXIS_Y,     AXIS_Z,        AXIS_RZ,
                                   AXIS_HAT_X, AXIS_HAT_Y, AXIS_LTRIGGER, AXIS_RTRIGGER};
    uint32_t slot = 0;
    mwinAndroidPadLayout layout = Layout(context, KeyBit(KEY_BUTTON_A), axes, 8, &slot);
    const float before[] = {0.5f, -0.5f, 0.0f, 0.0f, -1.0f, 0.0f, 0.25f, 0.0f};
    mwinAndroidPadAxes(context, slot, &layout, before, s_timeNs);
    const float broken[] = {NAN, INFINITY, -INFINITY, 7.0f, NAN, 1.0f, NAN, INFINITY};
    mwinAndroidPadAxes(context, slot, &layout, broken, s_timeNs);
    mwinGamepadState state = StateOf(context, slot);
    CHECK(state.axes[mwin_padStickLeftX] == 0.5f && state.axes[mwin_padTriggerLeft] == 0.25f &&
              state.buttons == 1u << mwin_padDpadLeft,
          "NaN reads nothing: a stick, a trigger and a hat keep their values");
    CHECK(state.axes[mwin_padStickLeftY] == 1.0f && state.axes[mwin_padStickRightX] == -1.0f &&
              state.axes[mwin_padStickRightY] == 1.0f && state.axes[mwin_padTriggerRight] == 1.0f,
          "infinities and values past the range held to it");
    static const int32_t rawAxes[] = {AXIS_X, AXIS_Y, AXIS_HAT_X};
    layout = Layout(context, KeyBit(KEY_BUTTON_1), rawAxes, 3, &slot);
    const float rawBefore[] = {0.25f, 0.25f, 0.25f};
    mwinAndroidPadAxes(context, slot, &layout, rawBefore, s_timeNs);
    const float rawBroken[] = {2.5f, -3.0f, NAN};
    mwinAndroidPadAxes(context, slot, &layout, rawBroken, s_timeNs);
    float read[3] = {0};
    size_t count = 0;
    CHECK(mwinGamepad_GetRawAxes(context, mwinGamepadIdOf(context, slot), read, 3, &count) ==
                  mwin_success &&
              count == 3 && read[0] == 1.0f && read[1] == -1.0f && read[2] == 0.25f,
          "a raw value held to -1..1, NaN reading nothing");
    Drain(program, context);
}

static void RepairStep(Program* program, mwinContext* context, int step)
{
    if (step == 0)
    {
        CheckRepaired(program, context);
        program->done = true;
    }
}

static void Step(Program* program, mwinContext* context, int step)
{
    switch (step)
    {
    case 0:
        CheckKnown(program, context);
        CheckGeneric(program, context);
        CheckTriggers(program, context);
        CheckRaw(program, context);
        CheckEdges(program, context);
        program->done = true;
        break;
    default:
        break;
    }
}

int main(void)
{
    Program program = {.step = Step};
    CHECK(Run(&program) == mwin_success && program.done, "the program runs");
    Program buttons = {.step = ButtonsStep};
    CHECK(Run(&buttons) == mwin_success && buttons.done, "the program of buttons runs");
    Program all = {.step = AllAxesStep};
    mwinContextDef def = mwinDefaultContextDef();
    def.limits.rawAxesPerGamepad = MWIN_ANDROID_PAD_AXES;
    CHECK(RunWith(&all, def) == mwin_success && all.done, "the program of 64 axes runs");
    Program repaired = {.step = RepairStep};
    CHECK(Run(&repaired) == mwin_success && repaired.done, "the program of repairs runs");
    return s_failures == 0 ? 0 : 1;
}
