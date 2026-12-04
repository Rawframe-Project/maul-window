// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The web backend's device motion in headless Chrome, whose events are
// dispatched here as a phone's browser fires them: asked for and done
// once Chrome, which asks no one, grants it; devicemotion's acceleration, its
// gravity and rotation rate and deviceorientation's attitude, in the
// display's axes as the screen's angle turns them; a value another
// script puts in the queue that is not finite dropped; the events no
// longer listened to once no window asks. Then Safari's question, faked:
// asked at the user's next gesture, denied or granted as the user
// answers, and not asked again once granted. A real device's sensors and
// Safari's own prompt are not exercised.

#include "test_harness.h"
#include "web_js.h"

#include "maul-window/event.h"
#include "maul-window/input.h"

#include <math.h>
#include <stdio.h>

#define DEADLINE_MS 10000.0
// Frames a step waits for the page's records to reach the program.
#define SETTLE 3

typedef enum Phase
{
    phaseCreate,
    phaseReadings,
    phaseTurned,
    phaseHostile,
    phaseStopping,
    phaseQuiet,
    phaseDenied,
    phaseGranted,
    phaseDone,
} Phase;

typedef struct Program
{
    Phase phase;
    double startMs;
    int frames;
    mwinWindowId window;
    mwinRequestId request;
    int outcome;
    bool timedOut;
} Program;

// clang-format off
// A phone's events: the acceleration with and without gravity, the
// rotation rate in degrees a second, and the orientation's angles.
EM_JS(void, Move, (double x, double y, double z, double alpha), {
    window.dispatchEvent(new DeviceMotionEvent('devicemotion', {
        acceleration: {x: 0, y: 0, z: 0},
        accelerationIncludingGravity: {x, y, z},
        rotationRate: {alpha, beta: 0, gamma: 0},
        interval: 16,
    }));
    window.dispatchEvent(new DeviceOrientationEvent('deviceorientation', {
        alpha, beta: 0, gamma: 0, absolute: false,
    }));
});

// A motion event with only part of a group: no reading of it.
EM_JS(void, MovePartly, (void), {
    window.dispatchEvent(new DeviceMotionEvent('devicemotion', {
        accelerationIncludingGravity: {x: 5},
    }));
});

// The screen turned as a phone's turns it.
EM_JS(void, Turn, (int angle), {
    Object.defineProperty(screen.orientation, 'angle', {configurable: true, get: () => angle});
});

// Another script's records in the queue: values that are not finite.
EM_JS(void, Hostile, (void), {
    for (const state of Module.mwinWeb.values()) {
        state.push(29, -1, 3, NaN, Infinity, 0, NaN, 0, 0, 0);
        state.push(30, -1, 1, 0, 0, 0, -Infinity, 0, 0, 0);
        state.push(31, -1, 0, NaN, 0, 0, 0, 0, 0, 0);
        state.push(31, -1, 0, 1e30, 0, 0, 0, 0, 0, 1e9);
    }
});

// Safari's question, answered as the user would, on a page not granted
// yet: refused without a gesture of the user's, as Safari refuses it;
// asked counts the questions put to the user.
EM_JS(void, FakeQuestion, (bool granted), {
    globalThis.mwinAsked = 0;
    for (const state of Module.mwinWeb.values()) {
        state.motionGranted = false;
    }
    DeviceMotionEvent.requestPermission = () => {
        if (!globalThis.mwinGesture) {
            return Promise.reject(new DOMException('a gesture first', 'NotAllowedError'));
        }
        globalThis.mwinAsked++;
        return Promise.resolve(granted ? 'granted' : 'denied');
    };
});

EM_JS(int, Asked, (void), {
    return globalThis.mwinAsked;
});

// The user's tap, once the page has seen the question refused.
EM_JS(void, Tap, (void), {
    setTimeout(() => {
        globalThis.mwinGesture = true;
        document.dispatchEvent(new PointerEvent('pointerup', {bubbles: true}));
        globalThis.mwinGesture = false;
    }, 0);
});
// clang-format on

static bool Near(float a, float b)
{
    return fabsf(a - b) < 1e-4f;
}

static void Drain(mwinContext* context, Program* program)
{
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        const mwinCompletion* completion = &event.data.completion;
        if (event.kind == mwin_eventRequestCompleted &&
            completion->request.index1 == program->request.index1 &&
            completion->request.generation == program->request.generation)
        {
            program->outcome = completion->outcome;
        }
    }
}

static void Ask(mwinContext* context, Program* program, bool enabled)
{
    program->outcome = -1;
    CHECK(mwinWindow_RequestDeviceMotion(context, program->window, enabled, &program->request) ==
              mwin_success,
          "ask");
    Drain(context, program);
}

static mwinDeviceMotion Take(mwinContext* context)
{
    mwinDeviceMotion motion;
    CHECK(mwinContext_TakeDeviceMotion(context, &motion) == mwin_success, "take");
    return motion;
}

static bool Ready(const Program* program)
{
    bool answered = program->phase == phaseCreate || program->phase == phaseReadings ||
                    program->phase == phaseDenied || program->phase == phaseGranted;
    return program->frames >= SETTLE && (!answered || program->outcome >= 0);
}

static bool IsUnit(const float q[4])
{
    return Near(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3], 1.0f);
}

// Checks what the phase waited for, and starts the next.
static void Advance(mwinContext* context, Program* program)
{
    mwinDeviceMotion motion;
    switch (program->phase)
    {
    case phaseCreate:
        CHECK(program->outcome == mwin_outcomeDone, "the window made");
        Ask(context, program, true);
        break;
    case phaseReadings:
        CHECK(program->outcome == mwin_outcomeDone, "done once Chrome, asking no one, grants it");
        // The pump since listens.
        Move(0.0, 0.0, 9.80665, 90.0);
        break;
    case phaseTurned:
        motion = Take(context);
        CHECK(motion.sensors == (mwin_sensorAcceleration | mwin_sensorRotationRate |
                                 mwin_sensorGravity | mwin_sensorAttitude),
              "every sensor read");
        CHECK(Near(motion.acceleration[2], 9.80665f) && Near(motion.gravity[2], 9.80665f) &&
                  Near(motion.rotationRate[2], 1.5707963f) && Near(motion.rotationRate[0], 0.0f),
              "the acceleration, gravity, and alpha's rate about z in radians");
        CHECK(Near(motion.attitude[2], 0.70710678f) && Near(motion.attitude[3], 0.70710678f),
              "alpha a turn about z");
        CHECK(motion.timeNs > 0, "the reading's time");
        Turn(90);
        Move(1.0, 2.0, 3.0, 0.0);
        MovePartly();
        break;
    case phaseHostile:
        motion = Take(context);
        CHECK(Near(motion.acceleration[0], -2.0f) && Near(motion.acceleration[1], 1.0f) &&
                  Near(motion.acceleration[2], 3.0f),
              "the display's axes as the screen turned; a part of a group no reading");
        CHECK(Near(motion.attitude[2], -0.70710678f) && Near(motion.attitude[3], 0.70710678f),
              "the attitude of the display's axes");
        Hostile();
        break;
    case phaseStopping:
        motion = Take(context);
        CHECK(Near(motion.acceleration[0], -2.0f) && Near(motion.acceleration[1], 1.0f) &&
                  Near(motion.gravity[0], -2.0f) && Near(motion.gravity[1], 1.0f) &&
                  Near(motion.rotationRate[2], 0.0f) && IsUnit(motion.attitude),
              "values that are not finite dropped; a huge angle still a turn");
        Ask(context, program, false);
        CHECK(program->outcome == mwin_outcomeDone, "no longer");
        break;
    case phaseQuiet:
        motion = Take(context);
        CHECK(motion.sensors == 0 && motion.timeNs == 0, "stopped: all zero");
        Move(9.0, 9.0, 9.0, 0.0);
        FakeQuestion(false);
        Ask(context, program, true);
        CHECK(program->outcome == -1 && Asked() == 0, "Safari's question waits for a gesture");
        Tap();
        break;
    case phaseDenied:
        CHECK(program->outcome == mwin_outcomeDenied && Asked() == 1 && Take(context).sensors == 0,
              "asked at the tap and denied; events no longer read");
        FakeQuestion(true);
        Ask(context, program, true);
        Tap();
        break;
    default:
        CHECK(program->outcome == mwin_outcomeDone && Asked() == 1, "granted");
        Ask(context, program, true);
        CHECK(program->outcome == mwin_outcomeDone && Asked() == 1, "not asked again");
        break;
    }
    program->phase += 1;
    program->frames = 0;
    program->startMs = mwinWebNow();
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    program->startMs = mwinWebNow();
    program->outcome = -1;
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){320.0f, 200.0f};
    return mwinCreateWindow(context, &def, &program->window, &program->request);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    Drain(context, program);
    program->frames += 1;
    if (Ready(program))
    {
        Advance(context, program);
    }
    if (program->phase == phaseDone)
    {
        return mwin_frameStop;
    }
    if (mwinWebNow() - program->startMs > DEADLINE_MS)
    {
        (void)printf("timed out in phase %d\n", (int)program->phase);
        program->timedOut = true;
        return mwin_frameStop;
    }
    return mwin_frameContinue;
}

static void Quit(mwinContext* context, mwinResult status, void* user)
{
    (void)context;
    const Program* program = user;
    CHECK(status == mwin_success && !program->timedOut && program->phase == phaseDone,
          "every phase ran in time");
    (void)printf("mwin-test: exit %d\n", s_failures == 0 ? 0 : 1);
}

int main(void)
{
    static Program program;
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.quit = Quit;
    def.user = &program;
    // With Emscripten mwinRun returns only when init failed; without it,
    // it returns once init succeeded and the page's frames run the program
    // on. Either way quit reports.
    if (mwinRun(&def) == mwin_success)
    {
        return 0;
    }
    (void)printf("mwin-test: exit 1\n");
    return 1;
}
