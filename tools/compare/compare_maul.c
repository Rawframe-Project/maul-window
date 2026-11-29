// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Maul Window's harness (bench.h): mwinRun's loop, the driver ticked at
// the end of each frame once the frame has drained the records.

#include "bench.h"
#include "pad_db.h"

#include "maul-window/event.h"
#include "maul-window/gamepad.h"
#include "maul-window/window.h"

#include <stdio.h>

typedef struct Harness
{
    Bench* bench;
    mwinWindowId window;
    mwinWindowId made;
    bool shown;
    bool pad;
} Harness;

static mwinContext* s_context;

static mwinWindowDef WindowDef(void)
{
    mwinWindowDef def = mwinDefaultWindowDef();
    def.title = "compare";
    def.titleLength = 7;
    def.size = (mwinSize){BENCH_WIDTH, BENCH_HEIGHT};
    return def;
}

static void Create(void* self)
{
    Harness* harness = self;
    mwinWindowDef def = WindowDef();
    harness->shown = false;
    if (mwinCreateWindow(s_context, &def, &harness->made, nullptr) != mwin_success)
    {
        harness->made = (mwinWindowId){0};
    }
}

static bool Shown(void* self)
{
    return ((Harness*)self)->shown;
}

static void Destroy(void* self)
{
    Harness* harness = self;
    (void)mwinDestroyWindow(s_context, harness->made);
}

static bool PadFound(void* self)
{
    return ((Harness*)self)->pad;
}

static mwinResult Init(mwinContext* context, void* user)
{
    Harness* harness = user;
    s_context = context;
    if (BenchCaseOf(harness->bench) == benchCreate)
    {
        return mwin_success;
    }
    mwinWindowDef def = WindowDef();
    return mwinCreateWindow(context, &def, &harness->window, nullptr);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Harness* harness = user;
    BenchCase which = BenchCaseOf(harness->bench);
    int counted = 0;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        switch (event.kind)
        {
        case mwin_eventShown:
            harness->shown = true;
            break;
        case mwin_eventGamepadAdded:
            harness->pad = true;
            break;
        case mwin_eventKeyDown:
        case mwin_eventKeyUp:
            counted += which == benchKeys;
            break;
        case mwin_eventCursorMoved:
            counted += which == benchMouse;
            break;
        case mwin_eventGamepadButtonDown:
        case mwin_eventGamepadButtonUp:
            counted += which == benchPad;
            break;
        default:
            break;
        }
    }
    BenchCount(harness->bench, counted);
    return BenchTick(harness->bench) ? mwin_frameContinue : mwin_frameStop;
}

static bool Lookup(int index)
{
    const BenchDevice* device = &benchDevices[index];
    return mwinFindPadMapping(&mwinLinuxPadDatabase, device->bus, device->vendor, device->product,
                              device->version) != nullptr;
}

int main(int argc, char** argv)
{
    Harness harness = {0};
    BenchRival rival = {Create, Shown, Destroy, PadFound, &harness};
    harness.bench = BenchStart(argc, argv, "maul", rival);
    if (harness.bench == nullptr)
    {
        return 1;
    }
    if (BenchCaseOf(harness.bench) == benchLookup)
    {
        BenchLookup(harness.bench, Lookup, benchKnownDevices);
        return BenchEnd(harness.bench, true);
    }
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &harness;
    def.context.limits.rawButtonsPerGamepad = BENCH_PAD_BUTTONS;
    mwinResult result = mwinRun(&def);
    if (result != mwin_success)
    {
        fprintf(stderr, "compare_maul: mwinRun answered %d\n", (int)result);
    }
    return BenchEnd(harness.bench, result == mwin_success);
}
