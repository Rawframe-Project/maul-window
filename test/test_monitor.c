// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The monitor contract against the test backend: hotplug records, facts
// including HDR, a snapshot with the primary first, changes merged per
// monitor, a window's monitor, ids that stay stale after a disconnect
// until the record is drained, and the monitor limit. Borderless
// fullscreen on a monitor moves the window there and answers done, on
// the null monitor stays on the window's own, and on a monitor unplugged
// is refused as stale with no request made.

#include "test_program.h"

#include <string.h>

static mwinMonitorInfo Info(const char* name, bool primary, float scale)
{
    mwinMonitorInfo info = {0};
    info.nameLength = (uint32_t)strlen(name);
    memcpy(info.name, name, info.nameLength);
    info.bounds = (mwinPixelRect){0, 0, 2560, 1440};
    info.workArea = (mwinPixelRect){0, 0, 2560, 1400};
    info.scale = scale;
    info.refreshMilliHz = 143856;
    info.primary = primary;
    info.hdr = (mwinHdrFacts){true, true, 1000.0f, 400.0f, 240.0f, 4.1666665f};
    return info;
}

static bool SameMonitor(mwinMonitorId a, mwinMonitorId b)
{
    return a.index1 == b.index1 && a.generation == b.generation;
}

// The monitors a test connects.
static mwinMonitorId s_monitors[4];

static void HotplugStep(Program* program, mwinContext* context, int step)
{
    mwinMonitorInfo info;
    if (step == 0)
    {
        mwinMonitorInfo side = Info("Side", false, 1.0f);
        mwinMonitorInfo main = Info("Main \xC3\x9C", true, 1.5f);
        CHECK(mwinAddTestMonitor(context, &side, &s_monitors[0]) == mwin_success &&
                  mwinAddTestMonitor(context, &main, &s_monitors[1]) == mwin_success,
              "two monitors");
        program->windows[0] = Create(context, nullptr);
        return;
    }
    Drain(program, context);
    if (step == 1)
    {
        CHECK(program->events[0].kind == mwin_eventMonitorAdded &&
                  program->events[1].kind == mwin_eventMonitorAdded &&
                  SameMonitor(program->events[1].data.monitor, s_monitors[1]) &&
                  program->events[0].window.index1 == 0,
              "hotplug records name the monitor and no window");
        mwinMonitorId listed[4];
        size_t count = 0;
        CHECK(mwinContext_GetMonitors(context, listed, 4, &count) == mwin_success && count == 2 &&
                  SameMonitor(listed[0], s_monitors[1]) && SameMonitor(listed[1], s_monitors[0]),
              "a snapshot, the primary first");
        CHECK(mwinContext_GetMonitors(context, listed, 2, &count) == mwin_success && count == 2,
              "a list that fits exactly");
        CHECK(mwinContext_GetMonitors(context, listed, 1, &count) == mwin_success && count == 2 &&
                  SameMonitor(listed[0], s_monitors[1]),
              "a short list is the primary, and says how many");
        CHECK(mwinMonitor_GetInfo(context, s_monitors[1], &info) == mwin_success &&
                  info.nameLength == 7 && memcmp(info.name, "Main \xC3\x9C", 7) == 0 &&
                  info.hdr.active && info.hdr.sdrWhiteNits == 240.0f &&
                  info.hdr.headroom == 4.1666665f && info.refreshMilliHz == 143856,
              "its facts");
        mwinWindowState state;
        CHECK(mwinWindow_GetState(context, program->windows[0], &state) == mwin_success &&
                  SameMonitor(state.monitor, s_monitors[1]),
              "a new window shows on the primary monitor");
        mwinMonitorInfo changed = Info("Main \xC3\x9C", true, 2.0f);
        CHECK(mwinMonitor_SetTestInfo(context, s_monitors[1], &changed) == mwin_success &&
                  mwinMonitor_SetTestInfo(context, s_monitors[1], &changed) == mwin_success &&
                  mwinMonitor_SetTestInfo(context, s_monitors[0], &changed) == mwin_success,
              "changes");
        mwinEvent move = {.kind = mwin_eventDisplayChanged, .window = program->windows[0]};
        move.data.monitor = s_monitors[0];
        CHECK(mwinContext_PostTestEvent(context, &move) == mwin_success, "the window moves");
        return;
    }
    if (step == 2)
    {
        CHECK(program->eventCount == 3 && program->events[0].kind == mwin_eventMonitorChanged &&
                  program->events[1].kind == mwin_eventMonitorChanged &&
                  !SameMonitor(program->events[0].data.monitor, program->events[1].data.monitor) &&
                  program->events[2].kind == mwin_eventDisplayChanged,
              "changes merge per monitor");
        CHECK(mwinRemoveTestMonitor(context, s_monitors[0]) == mwin_success, "unplugged");
        CHECK(mwinMonitor_GetInfo(context, s_monitors[0], &info) == mwin_errorStale &&
                  mwinRemoveTestMonitor(context, s_monitors[0]) == mwin_errorStale,
              "its id is stale at once");
        mwinMonitorInfo again = Info("Side", false, 1.0f);
        CHECK(mwinAddTestMonitor(context, &again, &s_monitors[2]) == mwin_success &&
                  s_monitors[2].index1 != s_monitors[0].index1,
              "plugged in again, it gets another slot while its removal waits");
        return;
    }
    CHECK(program->eventCount == 2 && program->events[0].kind == mwin_eventMonitorRemoved &&
              SameMonitor(program->events[0].data.monitor, s_monitors[0]) &&
              program->events[1].kind == mwin_eventMonitorAdded,
          "the removal, then the new connection");
    program->done = true;
}

static void TestHotplug(void)
{
    Program program = {.step = HotplugStep};
    CHECK(Run(&program) == mwin_success, "the program runs");
}

static void LimitStep(Program* program, mwinContext* context, int step)
{
    (void)step;
    mwinMonitorInfo info = Info("M", false, 1.0f);
    mwinMonitorId id;
    CHECK(mwinAddTestMonitor(context, &info, &s_monitors[0]) == mwin_success &&
              mwinAddTestMonitor(context, &info, &s_monitors[1]) == mwin_success,
          "two monitors");
    CHECK(mwinAddTestMonitor(context, &info, &id) == mwin_errorCapacity, "not three");
    mwinMonitorInfo bad = info;
    bad.name[0] = (char)0xFF;
    bad.nameLength = 1;
    CHECK(mwinMonitor_SetTestInfo(context, s_monitors[0], &bad) == mwin_success &&
              mwinMonitor_GetInfo(context, s_monitors[0], &info) == mwin_success &&
              info.nameLength == 0,
          "a name that is not UTF-8 is left empty");
    // 62 bytes of "a", then the first two of a three-byte character, as a
    // backend cutting a long name at 64 bytes leaves it.
    mwinMonitorInfo cut = info;
    memset(cut.name, 'a', 62);
    memcpy(cut.name + 62, "\xE3\x81", 2);
    cut.nameLength = MWIN_MONITOR_NAME_BYTES;
    CHECK(mwinMonitor_SetTestInfo(context, s_monitors[1], &cut) == mwin_success &&
              mwinMonitor_GetInfo(context, s_monitors[1], &info) == mwin_success &&
              info.nameLength == 62 && info.name[61] == 'a',
          "a name cut inside a character keeps its whole characters");
    cut.name[10] = (char)0xC0;
    CHECK(mwinMonitor_SetTestInfo(context, s_monitors[1], &cut) == mwin_success &&
              mwinMonitor_GetInfo(context, s_monitors[1], &info) == mwin_success &&
              info.nameLength == 10,
          "and one ill-formed within, its part before");
    memset(cut.name, 'a', MWIN_MONITOR_NAME_BYTES);
    cut.nameLength = MWIN_MONITOR_NAME_BYTES + 1;
    CHECK(mwinMonitor_SetTestInfo(context, s_monitors[1], &cut) == mwin_success &&
              mwinMonitor_GetInfo(context, s_monitors[1], &info) == mwin_success &&
              info.nameLength == MWIN_MONITOR_NAME_BYTES,
          "a length past the name's bytes read as the name's bytes");
    mwinEvent move = {.kind = mwin_eventDisplayChanged, .window = Create(context, nullptr)};
    move.data.monitor = (mwinMonitorId){5, 1};
    CHECK(mwinContext_PostTestEvent(context, &move) == mwin_errorStale,
          "no move to an unknown monitor");
    mwinEvent added = {.kind = mwin_eventMonitorAdded};
    mwinEvent changed = {.kind = mwin_eventMonitorChanged};
    CHECK(mwinContext_PostTestEvent(context, &added) == mwin_errorInvalid &&
              mwinContext_PostTestEvent(context, &changed) == mwin_errorInvalid,
          "hotplug is not a report, a change neither");
    program->done = true;
}

static void TestLimit(void)
{
    Program program = {.step = LimitStep};
    mwinContextDef def = mwinDefaultContextDef();
    def.limits.monitors = 2;
    CHECK(RunWith(&program, def) == mwin_success, "the program runs");
    def.limits.monitors = 200;
    CHECK(RunWith(&program, def) == mwin_errorInvalid, "notifications must cover the monitors");
}

// A removed monitor's slot is free again once its removal is read.
static void ReuseStep(Program* program, mwinContext* context, int step)
{
    mwinMonitorInfo info = Info("M", false, 1.0f);
    mwinMonitorId id;
    if (step == 0)
    {
        CHECK(mwinAddTestMonitor(context, &info, &s_monitors[0]) == mwin_success &&
                  mwinAddTestMonitor(context, &info, &s_monitors[1]) == mwin_success,
              "two monitors fill the slots");
        return;
    }
    Drain(program, context);
    if (step == 1)
    {
        CHECK(mwinRemoveTestMonitor(context, s_monitors[0]) == mwin_success &&
                  mwinAddTestMonitor(context, &info, &id) == mwin_errorCapacity,
              "the slot waits for its removal to be read");
        return;
    }
    CHECK(program->eventCount == 1 && program->events[0].kind == mwin_eventMonitorRemoved,
          "the removal read");
    CHECK(mwinAddTestMonitor(context, &info, &s_monitors[2]) == mwin_success &&
              s_monitors[2].index1 == s_monitors[0].index1 &&
              s_monitors[2].generation != s_monitors[0].generation,
          "then its slot takes a new monitor");
    program->done = true;
}

static void TestSlotReuse(void)
{
    Program program = {.step = ReuseStep};
    mwinContextDef def = mwinDefaultContextDef();
    def.limits.monitors = 2;
    CHECK(RunWith(&program, def) == mwin_success, "the program runs");
}

// The step's one completion of a request, with its outcome.
static bool Answered(const Program* program, mwinRequestId request, mwinOutcome outcome)
{
    int found = 0;
    for (int i = 0; i < program->eventCount; i++)
    {
        const mwinEvent* event = &program->events[i];
        found += event->kind == mwin_eventRequestCompleted &&
                 event->data.completion.request.index1 == request.index1 &&
                 event->data.completion.request.generation == request.generation &&
                 event->data.completion.outcome == outcome;
    }
    return found == 1;
}

static void FullscreenStep(Program* program, mwinContext* context, int step)
{
    mwinWindowState state;
    if (step == 0)
    {
        mwinMonitorInfo main = Info("Main", true, 1.0f);
        mwinMonitorInfo side = Info("Side", false, 2.0f);
        CHECK(mwinAddTestMonitor(context, &main, &s_monitors[0]) == mwin_success &&
                  mwinAddTestMonitor(context, &side, &s_monitors[1]) == mwin_success &&
                  mwinAddTestMonitor(context, &side, &s_monitors[2]) == mwin_success &&
                  mwinRemoveTestMonitor(context, s_monitors[2]) == mwin_success,
              "two monitors, and a third unplugged");
        program->windows[0] = Create(context, nullptr);
        return;
    }
    Drain(program, context);
    if (step == 1)
    {
        mwinRequestId id = {7, 7};
        CHECK(mwinWindow_RequestFullscreen(context, program->windows[0], s_monitors[2], &id) ==
                      mwin_errorStale &&
                  id.index1 == 0 && id.generation == 0,
              "fullscreen on an unplugged monitor is stale, and asks nothing");
        CHECK(mwinWindow_RequestFullscreen(nullptr, program->windows[0], s_monitors[1], &id) ==
                      mwin_errorInvalid &&
                  id.index1 == 0 &&
                  mwinWindow_RequestFullscreen(context, (mwinWindowId){9, 9}, s_monitors[2], &id) ==
                      mwin_errorStale,
              "no context is invalid before the monitor is looked at; a window not there is "
              "stale");
        CHECK(mwinWindow_RequestFullscreen(context, program->windows[0], s_monitors[1],
                                           &program->requests[0]) == mwin_success,
              "fullscreen on the other monitor asked");
        return;
    }
    CHECK(mwinWindow_GetState(context, program->windows[0], &state) == mwin_success,
          "the window's state");
    if (step == 2)
    {
        CHECK(Answered(program, program->requests[0], mwin_outcomeDone) &&
                  state.mode == mwin_modeBorderlessFullscreen &&
                  SameMonitor(state.monitor, s_monitors[1]),
              "the window moves to that monitor, fullscreen, and the request is done");
        CHECK(mwinWindow_RequestFullscreen(context, program->windows[0], (mwinMonitorId){0},
                                           &program->requests[1]) == mwin_success,
              "fullscreen on the null monitor asked");
        return;
    }
    CHECK(Answered(program, program->requests[1], mwin_outcomeDone) &&
              state.mode == mwin_modeBorderlessFullscreen &&
              SameMonitor(state.monitor, s_monitors[1]),
          "the null monitor keeps the window on its own monitor");
    program->done = true;
}

static void TestFullscreen(void)
{
    Program program = {.step = FullscreenStep};
    CHECK(Run(&program) == mwin_success && program.done, "the program runs");
}

int main(void)
{
    TestHotplug();
    TestFullscreen();
    TestLimit();
    TestSlotReuse();
    return s_failures == 0 ? 0 : 1;
}
