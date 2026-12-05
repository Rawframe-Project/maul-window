// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Fuzzes Android's pointers through the motion translator, as the
// system's motion events hand them over (android_input.c reads each
// event into samples): samples of any action, pointer index, button
// state, scrolling and time, with up to 16 pointers of any id, tool,
// position, pressure, tilt and orientation, their values whole numbers
// or any bits a float can hold, and the pointers forgotten now and then
// as when the application suspends. Each input runs on a context of the
// test backend, its records read after every sample. A touch's id is
// never one seen before, and a touch moves, ends or is cancelled only
// while it is down; a finger put down is a touch, or a reset tells the
// program what was lost; positions, pressures and a pen's tilts are
// finite and within the contract's ranges (a touch's pressure -1 where
// unmeasured); a mouse button goes down
// only when it is up and up only when it is down, and every record
// holds the buttons held.

#include "android_motion.h"
#include "fuzz_expect.h"

#include "maul-window/event.h"
#include "maul-window/window.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static const uint8_t* s_data;
static size_t s_size;

static void Take(void* out, size_t bytes)
{
    size_t taken = bytes < s_size ? bytes : s_size;
    memset(out, 0, bytes);
    memcpy(out, s_data, taken);
    s_data += taken;
    s_size -= taken;
}

// A float of the input: a whole number in hundredths, or, when raw is
// set, any bits, infinities and NaNs among them.
static float TakeFloat(bool raw)
{
    uint32_t bits = 0;
    Take(&bits, sizeof(bits));
    if (raw)
    {
        float value = 0.0f;
        memcpy(&value, &bits, sizeof(value));
        return value;
    }
    return (float)(int16_t)bits / 100.0f;
}

// The touches the records said are down, the highest touch id they
// named, and the mouse buttons they said are held.
typedef struct Model
{
    uint64_t down[MWIN_ANDROID_POINTERS * 2];
    uint32_t downCount;
    uint64_t highest;
    mwinMouseButtons buttons;
} Model;

static int32_t FindDown(const Model* model, uint64_t id)
{
    for (uint32_t i = 0; i < model->downCount; i++)
    {
        if (model->down[i] == id)
        {
            return (int32_t)i;
        }
    }
    return -1;
}

static bool IsFinitePosition(mwinPosition position)
{
    return isfinite(position.x) && isfinite(position.y);
}

static bool IsUnit(float value)
{
    return value >= 0.0f && value <= 1.0f;
}

// Reads the records a sample made, against the model; whether a touch
// went down, and whether a reset came.
static void Read(mwinContext* context, Model* model, bool* touchedOut, bool* resetOut)
{
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        const mwinTouchEvent* touch = &event.data.touch;
        const mwinPointerEvent* pointer = &event.data.pointer;
        const mwinPenEvent* pen = &event.data.pen;
        switch (event.kind)
        {
        case mwin_eventTouchDown:
            Expect(touch->id > model->highest);
            Expect(model->downCount < MWIN_ANDROID_POINTERS);
            Expect(IsFinitePosition(touch->position));
            Expect(IsUnit(touch->pressure) || touch->pressure == -1.0f);
            model->highest = touch->id;
            model->down[model->downCount++] = touch->id;
            *touchedOut = true;
            break;
        case mwin_eventTouchMoved:
        case mwin_eventTouchUp:
        case mwin_eventTouchCancelled:
        {
            int32_t at = FindDown(model, touch->id);
            Expect(at >= 0);
            Expect(IsFinitePosition(touch->position));
            Expect(IsUnit(touch->pressure) || touch->pressure == -1.0f);
            if (event.kind != mwin_eventTouchMoved)
            {
                model->down[at] = model->down[--model->downCount];
            }
            break;
        }
        case mwin_eventPenMoved:
        case mwin_eventPenDown:
        case mwin_eventPenUp:
        case mwin_eventPenButtonDown:
        case mwin_eventPenButtonUp:
            Expect(IsFinitePosition(pen->position) && IsUnit(pen->pressure));
            Expect(isfinite(pen->tiltX) && fabsf(pen->tiltX) <= 90.0f);
            Expect(isfinite(pen->tiltY) && fabsf(pen->tiltY) <= 90.0f);
            Expect(event.kind != mwin_eventPenDown || (pen->flags & mwin_penContact) != 0);
            Expect(event.kind != mwin_eventPenUp || (pen->flags & mwin_penContact) == 0);
            break;
        case mwin_eventButtonDown:
        case mwin_eventButtonUp:
        {
            Expect(pointer->button >= mwin_mouseButtonLeft &&
                   pointer->button <= mwin_mouseButtonForward);
            mwinMouseButtons bit = mwinMouseBit(pointer->button);
            bool down = event.kind == mwin_eventButtonDown;
            Expect(((model->buttons & bit) != 0) != down);
            model->buttons = down ? model->buttons | bit : model->buttons & ~bit;
            ExpectEqual(pointer->buttons, model->buttons);
            Expect(IsFinitePosition(pointer->position));
            Expect(!down || pointer->clickCount >= 1);
            break;
        }
        case mwin_eventCursorMoved:
        case mwin_eventCursorEntered:
            ExpectEqual(pointer->buttons, model->buttons);
            Expect(IsFinitePosition(pointer->position));
            break;
        case mwin_eventWheel:
            Expect(isfinite(event.data.wheel.x) && isfinite(event.data.wheel.y));
            break;
        case mwin_eventInputStateReset:
            *resetOut = true;
            break;
        default:
            break;
        }
    }
}

// Whether a sample puts a finger down: a press of a finger the
// translator takes as a touch.
static bool PutsFingerDown(const mwinAndroidMotion* motion)
{
    if (motion->action != mwin_androidDown && motion->action != mwin_androidPointerDown)
    {
        return false;
    }
    const mwinAndroidPointer* first = motion->count > 0 ? &motion->pointers[0] : nullptr;
    bool firstPen = first != nullptr &&
                    (first->tool == mwin_androidStylus || first->tool == mwin_androidEraser);
    if ((motion->mouse && !firstPen) || motion->index >= motion->count)
    {
        return false;
    }
    mwinAndroidTool tool = motion->pointers[motion->index].tool;
    return tool == mwin_androidFinger || tool == mwin_androidMouse;
}

static void TakeSample(mwinAndroidMotion* motion, bool* forgetOut)
{
    struct
    {
        uint8_t action;
        uint8_t index;
        uint8_t flags;
        uint8_t buttons;
        uint8_t count;
        uint8_t modifiers;
        uint16_t since;
    } head;
    Take(&head, sizeof(head));
    bool raw = (head.flags & 4u) != 0;
    *forgetOut = (head.flags & 8u) != 0;
    *motion = (mwinAndroidMotion){
        .action = (mwinAndroidAction)(head.action % (mwin_androidOther + 1u)),
        .index = head.index % (MWIN_ANDROID_POINTERS + 2u),
        .mouse = (head.flags & 1u) != 0,
        .buttons = (head.flags & 2u) != 0 ? head.buttons : head.buttons & 0x3Fu,
        .modifiers = head.modifiers & 0x3Fu,
        .timeNs = motion->timeNs + (uint64_t)head.since * 1000000u,
        .count = head.count % (MWIN_ANDROID_POINTERS + 1u),
    };
    motion->scroll.x = TakeFloat(raw);
    motion->scroll.y = TakeFloat(raw);
    for (uint32_t i = 0; i < motion->count; i++)
    {
        uint8_t shape[2];
        Take(shape, sizeof(shape));
        mwinAndroidPointer* pointer = &motion->pointers[i];
        // Few ids, so that the same comes again.
        pointer->id = shape[0] % 24u;
        pointer->tool = (mwinAndroidTool)(shape[1] % (mwin_androidMouse + 1u));
        pointer->position.x = TakeFloat(raw);
        pointer->position.y = TakeFloat(raw);
        pointer->pressure = TakeFloat(raw);
        pointer->tilt = TakeFloat(raw);
        pointer->orientation = TakeFloat(raw);
    }
}

static mwinResult Init(mwinContext* context, void* user)
{
    (void)user;
    mwinWindowDef def = mwinDefaultWindowDef();
    mwinWindowId window = {0};
    ExpectEqual(mwinCreateWindow(context, &def, &window, nullptr), mwin_success);
    uint32_t slot = window.index1 - 1;
    static mwinAndroidPointers pointers;
    pointers = (mwinAndroidPointers){.doubleClickNs = 500000000u};
    Model model = {0};
    mwinAndroidMotion motion = {0};
    bool touched = false;
    bool reset = false;
    Read(context, &model, &touched, &reset);
    while (s_size > 0)
    {
        bool forget = false;
        TakeSample(&motion, &forget);
        if (forget)
        {
            // The core resets every window as the application suspends.
            mwinAndroidForgetPointers(&pointers);
            model.downCount = 0;
            model.buttons = 0;
        }
        touched = false;
        reset = false;
        mwinAndroidMotionSample(context, slot, &pointers, &motion);
        Read(context, &model, &touched, &reset);
        Expect(!PutsFingerDown(&motion) || touched || reset);
    }
    return mwin_success;
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    (void)context;
    (void)user;
    return mwin_frameStop;
}

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    s_data = data;
    s_size = size;
    mwinAppDef def = mwinDefaultAppDef();
    def.context.backend = mwin_backendTest;
    def.init = Init;
    def.frame = Frame;
    ExpectEqual(mwinRun(&def), mwin_success);
    return 0;
}
