// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Window properties and native handles against the test backend: the
// style and opacity a creation leaves, requests for size limits, aspect
// ratio, style, opacity and background with their refusals, and the handle bundle of
// each surface generation.

#include "test_program.h"

#include "maul-window/native.h"

#include <math.h>

enum
{
    AllStyles =
        mwin_styleResizable | mwin_styleDecorated | mwin_styleAlwaysOnTop | mwin_styleCustomChrome,
};

static void PropertyStep(Program* program, mwinContext* context, int step)
{
    mwinWindowId window = program->windows[0];
    mwinWindowState state;
    if (step == 0)
    {
        program->windows[0] = Create(context, nullptr);
        return;
    }
    Drain(program, context);
    if (step == 1)
    {
        CHECK(mwinWindow_GetState(context, window, &state) == mwin_success &&
                  state.style == (mwin_styleResizable | mwin_styleDecorated) &&
                  state.opacity == 1.0f,
              "a new window's style and opacity");
        // The most equal to the least, and every style flag.
        CHECK(mwinWindow_RequestSizeLimits(context, window, (mwinSize){320.0f, 200.0f},
                                           (mwinSize){320.0f, 200.0f}, nullptr) == mwin_success &&
                  mwinWindow_RequestAspectRatio(context, window, 16, 9, nullptr) == mwin_success &&
                  mwinWindow_RequestStyle(context, window, AllStyles, nullptr) == mwin_success &&
                  mwinWindow_RequestOpacity(context, window, 0.5f, nullptr) == mwin_success &&
                  mwinWindow_RequestBackground(context, window, 0x336699FFu, nullptr) ==
                      mwin_success,
              "property requests");
        CHECK(mwinWindow_RequestSizeLimits(context, window, (mwinSize){320.0f, 200.0f},
                                           (mwinSize){100.0f, 0.0f},
                                           nullptr) == mwin_errorInvalid &&
                  mwinWindow_RequestSizeLimits(context, window, (mwinSize){-1.0f, 0.0f},
                                               (mwinSize){0.0f, 0.0f},
                                               nullptr) == mwin_errorInvalid &&
                  mwinWindow_RequestSizeLimits(context, window, (mwinSize){NAN, 0.0f},
                                               (mwinSize){0.0f, 0.0f},
                                               nullptr) == mwin_errorInvalid &&
                  mwinWindow_RequestAspectRatio(context, window, 16, 0, nullptr) ==
                      mwin_errorInvalid &&
                  mwinWindow_RequestStyle(context, window, 16, nullptr) == mwin_errorInvalid &&
                  mwinWindow_RequestOpacity(context, window, 1.5f, nullptr) == mwin_errorInvalid &&
                  mwinWindow_RequestOpacity(context, window, NAN, nullptr) == mwin_errorInvalid &&
                  mwinWindow_RequestBackground(context, window, 0x33669900u, nullptr) ==
                      mwin_errorInvalid,
              "crossed limits, a half ratio, unknown flags, an opacity out of range, a clear "
              "background");
        return;
    }
    if (step == 2)
    {
        CHECK(program->eventCount == 5 &&
                  mwinWindow_GetState(context, window, &state) == mwin_success &&
                  state.style == AllStyles && state.opacity == 0.5f,
              "carried out, the state follows");
        CHECK(mwinContext_SetTestAnswer(context, mwin_requestOpacity, mwin_outcomeUnsupported) ==
                      mwin_success &&
                  mwinWindow_RequestOpacity(context, window, 1.0f, nullptr) == mwin_success,
              "a platform without blending, asked for the most");
        return;
    }
    CHECK(program->eventCount == 1 &&
              program->events[0].data.completion.outcome == mwin_outcomeUnsupported &&
              mwinWindow_GetState(context, window, &state) == mwin_success && state.opacity == 0.5f,
          "a refused request leaves the state");
    program->done = true;
}

static void TestProperties(void)
{
    Program program = {.step = PropertyStep};
    CHECK(Run(&program) == mwin_success, "the program runs");
}

static void HandleStep(Program* program, mwinContext* context, int step)
{
    mwinWindowId window = program->windows[0];
    mwinNativeHandles handles;
    if (step == 0)
    {
        program->windows[0] = Create(context, nullptr);
        CHECK(mwinWindow_GetNativeHandles(context, program->windows[0], &handles) ==
                  mwin_errorState,
              "no surface before the platform makes the window");
        return;
    }
    Drain(program, context);
    if (step == 1)
    {
        CHECK(mwinWindow_GetNativeHandles(context, window, &handles) == mwin_success &&
                  handles.platform == mwin_platformTest && handles.surfaceGeneration == 1,
              "the first generation");
        mwinEvent lost = {.kind = mwin_eventSurfaceLost, .window = window};
        CHECK(mwinContext_PostTestEvent(context, &lost) == mwin_success, "the surface goes");
        return;
    }
    if (step == 2)
    {
        CHECK(mwinWindow_GetNativeHandles(context, window, &handles) == mwin_errorState,
              "no handles without a surface");
        mwinEvent restored = {.kind = mwin_eventSurfaceRestored, .window = window};
        CHECK(mwinContext_PostTestEvent(context, &restored) == mwin_success, "and comes back");
        return;
    }
    CHECK(mwinWindow_GetNativeHandles(context, window, &handles) == mwin_success &&
              handles.surfaceGeneration == 2,
          "the next generation, same window");
    CHECK(mwinDestroyWindow(context, window) == mwin_success &&
              mwinWindow_GetNativeHandles(context, window, &handles) == mwin_errorStale &&
              mwinWindow_GetNativeHandles(context, window, nullptr) == mwin_errorInvalid,
          "none for a destroyed window");
    program->done = true;
}

static void TestNativeHandles(void)
{
    Program program = {.step = HandleStep};
    CHECK(Run(&program) == mwin_success, "the program runs");
}

int main(void)
{
    TestProperties();
    TestNativeHandles();
    return s_failures == 0 ? 0 : 1;
}
