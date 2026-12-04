// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The device's motion on the test backend: asked for by a window, run
// while a window that asked shows, each sensor's latest reading turned
// into the display's axes, the angle turned summed and taken anew, a
// value that is not finite dropped with its sensor, and the motion
// started anew each time the sensors start or stop.

#include "test_program.h"

#include <float.h>
#include <math.h>

static bool Near(float a, float b)
{
    return fabsf(a - b) < 1e-5f;
}

static bool NearAll(const float* values, const float* expected, int count)
{
    for (int i = 0; i < count; i++)
    {
        if (!Near(values[i], expected[i]))
        {
            return false;
        }
    }
    return true;
}

// The outcome of a drained request's completion, or -1 without one.
static int Outcome(const Program* program, mwinRequestId request)
{
    for (int i = 0; i < program->eventCount; i++)
    {
        const mwinEvent* event = &program->events[i];
        if (event->kind == mwin_eventRequestCompleted &&
            SameId(event->data.completion.request, request))
        {
            return event->data.completion.outcome;
        }
    }
    return -1;
}

static bool IsOn(mwinContext* context)
{
    bool on = false;
    CHECK(mwinContext_IsTestDeviceMotionOn(context, &on) == mwin_success, "read the sensors");
    return on;
}

static bool Asks(mwinContext* context, mwinWindowId window)
{
    mwinWindowState state;
    CHECK(mwinWindow_GetState(context, window, &state) == mwin_success, "read the state");
    return state.deviceMotion;
}

static mwinDeviceMotion Take(mwinContext* context)
{
    mwinDeviceMotion motion;
    CHECK(mwinContext_TakeDeviceMotion(context, &motion) == mwin_success, "take the motion");
    return motion;
}

static void Post(mwinContext* context, const mwinDeviceMotion* reading, uint32_t quarterTurns)
{
    CHECK(mwinContext_PostTestDeviceMotion(context, reading, quarterTurns) == mwin_success,
          "a reading");
}

static void Misuse(mwinContext* context)
{
    mwinDeviceMotion motion;
    Fill(&motion, sizeof motion);
    mwinRequestId request = {1, 1};
    CHECK(mwinContext_TakeDeviceMotion(nullptr, &motion) == mwin_errorInvalid &&
              Zeroed(&motion, sizeof motion) &&
              mwinContext_TakeDeviceMotion(context, nullptr) == mwin_errorInvalid,
          "taking needs a context and an output");
    CHECK(mwinWindow_RequestDeviceMotion(nullptr, (mwinWindowId){1, 1}, true, &request) ==
                  mwin_errorInvalid &&
              request.index1 == 0 &&
              mwinWindow_RequestDeviceMotion(context, (mwinWindowId){9, 9}, true, &request) ==
                  mwin_errorStale,
          "asking needs a context and a live window");
    mwinDeviceMotion reading = {0};
    bool on = true;
    CHECK(mwinContext_PostTestDeviceMotion(context, nullptr, 0) == mwin_errorInvalid &&
              mwinContext_PostTestDeviceMotion(context, &reading, 4) == mwin_errorInvalid &&
              mwinContext_IsTestDeviceMotionOn(context, nullptr) == mwin_errorInvalid &&
              mwinContext_IsTestDeviceMotionOn(nullptr, &on) == mwin_errorInvalid && !on,
          "the test hooks check theirs");
    motion = Take(context);
    CHECK(Zeroed(&motion, sizeof motion) && !IsOn(context), "off at the start, all zero");
}

// Four readings 10 ms apart, face up: the first only starts the clock.
static void Readings(mwinContext* context)
{
    mwinDeviceMotion reading = {
        .sensors = mwin_sensorAcceleration | mwin_sensorRotationRate,
        .acceleration = {0.0f, 0.0f, 9.80665f},
        .rotationRate = {1.0f, -2.0f, 0.5f},
    };
    for (uint64_t i = 0; i < 4; i++)
    {
        reading.timeNs = 5000000 + i * 10000000;
        Post(context, &reading, 0);
    }
    mwinDeviceMotion motion = Take(context);
    CHECK(motion.sensors == (mwin_sensorAcceleration | mwin_sensorRotationRate) &&
              motion.acceleration[2] == 9.80665f && motion.rotationRate[1] == -2.0f &&
              Near(motion.rotation[0], 0.03f) && Near(motion.rotation[1], -0.06f) &&
              Near(motion.rotation[2], 0.015f) && motion.timeNs == 35000000 &&
              motion.gravity[2] == 0.0f && motion.attitude[3] == 0.0f,
          "the latest readings, the angle summed over 30 ms, the sensors absent at 0");
    motion = Take(context);
    CHECK(motion.rotation[0] == 0.0f && motion.acceleration[2] == 9.80665f,
          "each take starts the angle anew, and keeps the readings");
    // A second later: a gap, which turns the device by 100 ms of rate.
    reading.timeNs = 1035000000;
    Post(context, &reading, 0);
    motion = Take(context);
    CHECK(Near(motion.rotation[0], 0.1f) && motion.timeNs == 1035000000, "a gap counts 100 ms");
}

// The device turned a quarter at a time, counter-clockwise: its axes
// turned the other way into the display's.
static void Turns(mwinContext* context)
{
    mwinDeviceMotion reading = {
        .sensors = mwin_sensorAcceleration | mwin_sensorGravity | mwin_sensorAttitude,
        .acceleration = {1.0f, 2.0f, 3.0f},
        .gravity = {0.0f, 9.80665f, 0.0f},
        .attitude = {0.0f, 0.0f, 0.0f, 1.0f},
        .timeNs = 2000000000,
    };
    static const float s_acceleration[4][3] = {
        {1.0f, 2.0f, 3.0f}, {-2.0f, 1.0f, 3.0f}, {-1.0f, -2.0f, 3.0f}, {2.0f, -1.0f, 3.0f}};
    static const float s_gravity[4][3] = {{0.0f, 9.80665f, 0.0f},
                                          {-9.80665f, 0.0f, 0.0f},
                                          {0.0f, -9.80665f, 0.0f},
                                          {9.80665f, 0.0f, 0.0f}};
    // The display's x is the device's turned -90 degrees about z for each
    // quarter: a turn of the device's attitude by that about z.
    static const float s_attitude[4][4] = {{0.0f, 0.0f, 0.0f, 1.0f},
                                           {0.0f, 0.0f, -0.70710678f, 0.70710678f},
                                           {0.0f, 0.0f, -1.0f, 0.0f},
                                           {0.0f, 0.0f, -0.70710678f, -0.70710678f}};
    for (uint32_t turns = 0; turns < 4; turns++)
    {
        Post(context, &reading, turns);
        mwinDeviceMotion motion = Take(context);
        CHECK(NearAll(motion.acceleration, s_acceleration[turns], 3) &&
                  NearAll(motion.gravity, s_gravity[turns], 3) &&
                  NearAll(motion.attitude, s_attitude[turns], 4),
              "the readings in the display's axes");
    }
    // A device lying on its back, turned 90 degrees about x, and shown
    // in landscape: the display's x is the device's -y, which the
    // attitude takes to the world's -z.
    reading.attitude[0] = 0.70710678f;
    reading.attitude[3] = 0.70710678f;
    Post(context, &reading, 1);
    mwinDeviceMotion motion = Take(context);
    float x = motion.attitude[0];
    float y = motion.attitude[1];
    float z = motion.attitude[2];
    float w = motion.attitude[3];
    // The display's x, (1, 0, 0), rotated by the attitude.
    float worldX[3] = {1.0f - 2.0f * (y * y + z * z), 2.0f * (x * y + w * z),
                       2.0f * (x * z - w * y)};
    CHECK(NearAll(worldX, (const float[]){0.0f, 0.0f, -1.0f}, 3),
          "the attitude takes the display's axes to the world's");
    reading.sensors = mwin_sensorRotationRate;
    reading.rotationRate[0] = 1.0f;
    reading.rotationRate[1] = 2.0f;
    reading.rotationRate[2] = 3.0f;
    Post(context, &reading, 3);
    motion = Take(context);
    CHECK(NearAll(motion.rotationRate, (const float[]){2.0f, -1.0f, 3.0f}, 3),
          "the rotation rate too");
}

// What the platform hands over is checked: a value that is not finite
// is dropped with its sensor, an attitude is made a unit or dropped.
static void Hostile(mwinContext* context)
{
    mwinDeviceMotion before = Take(context);
    mwinDeviceMotion reading = {
        .sensors = mwin_sensorAcceleration | mwin_sensorRotationRate | mwin_sensorGravity |
                   mwin_sensorAttitude,
        .acceleration = {NAN, 0.0f, 0.0f},
        .rotationRate = {0.0f, INFINITY, 0.0f},
        .gravity = {0.0f, 0.0f, -INFINITY},
        .attitude = {0.0f, 0.0f, 0.0f, 0.0f},
        .timeNs = 3000000000,
    };
    Post(context, &reading, 0);
    mwinDeviceMotion motion = Take(context);
    CHECK(NearAll(motion.acceleration, before.acceleration, 3) &&
              NearAll(motion.rotationRate, before.rotationRate, 3) &&
              NearAll(motion.gravity, before.gravity, 3) &&
              NearAll(motion.attitude, before.attitude, 4) && motion.rotation[1] == 0.0f,
          "values that are not finite and a zero attitude dropped");
    reading.attitude[2] = NAN;
    reading.attitude[3] = 1.0f;
    Post(context, &reading, 0);
    motion = Take(context);
    CHECK(NearAll(motion.attitude, before.attitude, 4), "an attitude that is not finite dropped");
    reading.sensors = mwin_sensorAttitude;
    reading.attitude[2] = 0.0f;
    reading.attitude[3] = 2.0f;
    Post(context, &reading, 0);
    motion = Take(context);
    CHECK(NearAll(motion.attitude, (const float[]){0.0f, 0.0f, 0.0f, 1.0f}, 4),
          "an attitude made a unit");
    // The largest rate over 100 ms at a time: twenty would pass the
    // float's end.
    reading.sensors = mwin_sensorRotationRate;
    reading.rotationRate[1] = FLT_MAX;
    for (uint64_t i = 1; i <= 20; i++)
    {
        reading.timeNs = 3000000000 + i * 100000000;
        Post(context, &reading, 0);
    }
    motion = Take(context);
    CHECK(isfinite(motion.rotation[1]) && motion.rotation[1] > 1.0e38f,
          "an angle summed past the float's end kept finite");
}

static void Step(Program* program, mwinContext* context, int step)
{
    Drain(program, context);
    mwinDeviceMotion reading = {
        .sensors = mwin_sensorAcceleration,
        .acceleration = {1.0f, 1.0f, 1.0f},
        .timeNs = 1,
    };
    switch (step)
    {
    case 0:
        Misuse(context);
        program->windows[0] = Create(context, nullptr);
        program->windows[1] = Create(context, nullptr);
        return;
    case 1:
        Post(context, &reading, 0);
        CHECK(Take(context).sensors == 0 && !Asks(context, program->windows[0]),
              "a reading before the sensors run left out");
        CHECK(mwinWindow_RequestDeviceMotion(context, program->windows[0], true,
                                             &program->requests[0]) == mwin_success,
              "ask for the sensors");
        return;
    case 2:
        CHECK(Outcome(program, program->requests[0]) == mwin_outcomeDone &&
                  Asks(context, program->windows[0]) && IsOn(context),
              "asked: the state says so, and the sensors run");
        Readings(context);
        Turns(context);
        Hostile(context);
        CHECK(mwinWindow_RequestDeviceMotion(context, program->windows[0], false,
                                             &program->requests[1]) == mwin_success,
              "no longer");
        return;
    case 3:
    {
        CHECK(Outcome(program, program->requests[1]) == mwin_outcomeDone &&
                  !Asks(context, program->windows[0]) && !IsOn(context),
              "the sensors stop");
        mwinDeviceMotion motion = Take(context);
        CHECK(Zeroed(&motion, sizeof motion), "stopped: the motion starts anew");
        Post(context, &reading, 0);
        CHECK(Take(context).sensors == 0, "a reading while they are off left out");
        CHECK(mwinWindow_RequestVisible(context, program->windows[0], false, nullptr) ==
                      mwin_success &&
                  mwinWindow_RequestDeviceMotion(context, program->windows[0], true, nullptr) ==
                      mwin_success,
              "hide the window, and ask again");
        return;
    }
    case 4:
        CHECK(Asks(context, program->windows[0]) && !IsOn(context),
              "a hidden window's wish runs no sensor");
        CHECK(mwinWindow_RequestVisible(context, program->windows[0], true, nullptr) ==
                  mwin_success,
              "show it");
        return;
    case 5:
        CHECK(IsOn(context), "shown again: they run");
        Post(context, &reading, 0);
        CHECK(Take(context).sensors == mwin_sensorAcceleration, "and keep readings");
        CHECK(mwinContext_SetTestAnswer(context, mwin_requestDeviceMotion, mwin_outcomeDenied) ==
                      mwin_success &&
                  mwinWindow_RequestDeviceMotion(context, program->windows[1], true,
                                                 &program->requests[2]) == mwin_success &&
                  mwinDestroyWindow(context, program->windows[0]) == mwin_success,
              "a refused wish, and the window that asked gone");
        return;
    default:
    {
        CHECK(Outcome(program, program->requests[2]) == mwin_outcomeDenied &&
                  !Asks(context, program->windows[1]) && !IsOn(context),
              "refused: no window asks, and the sensors stop");
        mwinDeviceMotion motion = Take(context);
        CHECK(Zeroed(&motion, sizeof motion), "all zero");
        program->done = true;
    }
    }
}

int main(void)
{
    Program program = {.step = Step};
    CHECK(Run(&program) == mwin_success && program.done, "the program runs");
    return s_failures == 0 ? 0 : 1;
}
