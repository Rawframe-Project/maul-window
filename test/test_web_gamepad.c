// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The web backend's gamepads in headless Chrome (test/web_runner.cjs),
// against a stand-in for navigator.getGamepads() the test plays between
// frames: a standard pad and a raw one found with their names, vendors
// and products from Chrome's and Firefox's ids, a lone surrogate in a
// name as U+FFFD, the raw one's 40 buttons and 20 axes all read under a
// context limit of 20 axes; their controls posted
// when their timestamps move and not before, the standard mapping's
// buttons, sticks and analog triggers placed, a trigger held not posted
// again, raw values kept in range;
// dual-rumble played and reset; a pad with trigger-rumble given trigger
// rumble, its grips' rumble played with the triggers' as one effect,
// and the triggers played on alone once the grips' time ran out, or
// once the grips were stopped; a pad swapped for another at its index
// between two frames, its name of the most bytes kept whole, and one
// gone.

#include "test_harness.h"
#include "web_js.h"

#include "maul-window/event.h"
#include "maul-window/gamepad.h"

#include <string.h>

#define MAX_RECORDS 64

typedef enum Phase
{
    phaseFound,
    phaseMoved,
    phaseTriggers,
    phaseStill,
    phaseSwapped,
    phaseDone,
} Phase;

typedef struct Program
{
    Phase phase;
    mwinGamepadId standard;
    mwinGamepadId raw;
    mwinGamepadId triggers;
    double triggeredMs;
    mwinEvent records[MAX_RECORDS];
    int count;
} Program;

// clang-format off
// A standard pad at index 0 and a raw one at 1; neither pressed.
EM_JS(void, Install, (void), {
    const pad = (index, id, mapping, buttons, axes, actuator) => ({
        index, id, mapping, connected: true, timestamp: 1,
        buttons: Array.from({length: buttons}, () => ({pressed: false, value: 0})),
        axes: new Array(axes).fill(0), vibrationActuator: actuator});
    const effects = [];
    const actuator = {effects: ['dual-rumble'],
        playEffect: (type, params) => { effects.push([type, params]); return Promise.resolve('complete'); },
        reset: () => { effects.push(['reset']); return Promise.resolve('complete'); }};
    const triggers = Object.assign({}, actuator, {effects: ['dual-rumble', 'trigger-rumble']});
    const pads = [
        pad(0, 'Xbox 360 Controller (STANDARD GAMEPAD Vendor: 045e Product: 028e)', 'standard', 17,
            4, actuator),
        pad(1, '54c-9cc-Wireless Controller' + String.fromCharCode(0xDC00), "", 40, 20, null),
        pad(2, 'Xbox Wireless Controller (STANDARD GAMEPAD Vendor: 045e Product: 0b13)',
            'standard', 17, 4, triggers)];
    // The standard pad's left trigger held from the start.
    pads[0].buttons[6].value = 0.25;
    globalThis.mwinPads = {pad, pads, effects};
    Object.defineProperty(navigator, 'getGamepads', {value: () => pads, configurable: true});
});

// Presses and moves both pads, with new timestamps.
EM_JS(void, Move, (void), {
    const [standard, raw] = globalThis.mwinPads.pads;
    [0, 12, 16].forEach(i => standard.buttons[i].pressed = true);
    standard.buttons[7].value = 0.5;
    standard.axes[1] = -1;
    standard.timestamp = 2;
    raw.buttons[2].pressed = true;
    raw.buttons[39].pressed = true;
    raw.axes[0] = 2;
    raw.axes[1] = 0.25;
    raw.axes[19] = -0.5;
    raw.timestamp = 2;
});

// Lets go of the standard pad's button, its timestamp as it was.
EM_JS(void, Unstamped, (void), {
    globalThis.mwinPads.pads[0].buttons[0].pressed = false;
});

// The effects played, as "type strong weak duration" joined by ";".
EM_JS(bool, Played, (const char* expected), {
    const text = globalThis.mwinPads.effects.map(([type, params]) =>
        params ? `${type} ${params.strongMagnitude} ${params.weakMagnitude} ${params.duration}`
               : type).join(';');
    return text === UTF8ToString(expected);
});

// Whether the last effect is trigger-rumble with these strengths and a
// duration in a range; forgets the effects played.
EM_JS(bool, LastTriggers, (float strong, float weak, float left, float right, uint32_t least,
                           uint32_t most), {
    const effects = globalThis.mwinPads.effects;
    const [type, params] = effects[effects.length - 1] || [];
    effects.length = 0;
    return type === 'trigger-rumble' && params.strongMagnitude === strong &&
        params.weakMagnitude === weak && params.leftTrigger === left &&
        params.rightTrigger === right && params.duration >= least && params.duration <= most;
});

EM_JS(double, NowMs, (void), {
    return performance.now();
});

// The standard pad disconnected and another at its index; the raw one
// gone.
EM_JS(void, Swap, (void), {
    const state = globalThis.mwinPads;
    const old = state.pads[0];
    state.pads[0] = state.pad(0, 'Plain Pad'.padEnd(64, '.'), 'standard', 17, 4, null);
    state.pads[1] = null;
    window.dispatchEvent(Object.assign(new Event('gamepaddisconnected'), {gamepad: old}));
});
// clang-format on

EM_JS_DEPS(test_web_gamepad, "$UTF8ToString");

static const mwinEvent* Find(const Program* program, mwinEventKind type, int nth)
{
    for (int i = 0; i < program->count; i++)
    {
        if (program->records[i].kind == type && nth-- == 0)
        {
            return &program->records[i];
        }
    }
    return nullptr;
}

static bool Same(mwinGamepadId a, mwinGamepadId b)
{
    return a.index1 == b.index1 && a.generation == b.generation;
}

static bool Button(const Program* program, mwinGamepadId pad, uint8_t button, bool raw)
{
    for (int i = 0; i < program->count; i++)
    {
        const mwinEvent* event = &program->records[i];
        if (event->kind == mwin_eventGamepadButtonDown &&
            Same(event->data.gamepadButton.gamepad, pad) &&
            event->data.gamepadButton.button == button && event->data.gamepadButton.raw == raw)
        {
            return true;
        }
    }
    return false;
}

static bool Axis(const Program* program, mwinGamepadId pad, uint8_t axis, float value)
{
    for (int i = 0; i < program->count; i++)
    {
        const mwinEvent* event = &program->records[i];
        if (event->kind == mwin_eventGamepadAxisMoved &&
            Same(event->data.gamepadAxis.gamepad, pad) && event->data.gamepadAxis.axis == axis &&
            event->data.gamepadAxis.value == value)
        {
            return true;
        }
    }
    return false;
}

static bool Named(mwinContext* context, mwinGamepadId pad, const char* name, mwinGamepadInfo* info)
{
    return mwinGamepad_GetInfo(context, pad, info) == mwin_success &&
           info->nameLength == strlen(name) && memcmp(info->name, name, info->nameLength) == 0;
}

static void CheckFound(Program* program, mwinContext* context)
{
    const mwinEvent* first = Find(program, mwin_eventGamepadAdded, 0);
    const mwinEvent* second = Find(program, mwin_eventGamepadAdded, 1);
    CHECK(first != nullptr && second != nullptr, "both pads found");
    if (first == nullptr || second == nullptr)
    {
        return;
    }
    program->standard = first->data.gamepad;
    program->raw = second->data.gamepad;
    mwinGamepadInfo info;
    CHECK(Named(context, program->standard, "Xbox 360 Controller", &info) && info.mapped &&
              info.vendor == 0x045e && info.product == 0x028e &&
              info.capabilities == mwin_padRumble && info.battery == -1,
          "the standard pad: Chrome's id, mapped, with rumble");
    CHECK(Axis(program, program->standard, mwin_padTriggerLeft, 0.25f),
          "its trigger held from the start, posted as it is found");
    CHECK(Named(context, program->raw, "Wireless Controller\xEF\xBF\xBD", &info) && !info.mapped &&
              info.rawButtonCount == 40 && info.rawAxisCount == 20 && info.vendor == 0x054c &&
              info.product == 0x09cc && info.capabilities == 0,
          "the raw pad: Firefox's id, a lone surrogate as U+FFFD, its buttons and axes");
    const mwinEvent* third = Find(program, mwin_eventGamepadAdded, 2);
    program->triggers = third != nullptr ? third->data.gamepad : (mwinGamepadId){0};
    CHECK(third != nullptr &&
              mwinGamepad_GetInfo(context, program->triggers, &info) == mwin_success &&
              info.capabilities == (mwin_padRumble | mwin_padTriggerRumble),
          "a pad with trigger-rumble: trigger rumble granted");
    Move();
}

static void CheckMoved(Program* program, mwinContext* context)
{
    mwinGamepadId pad = program->standard;
    CHECK(Button(program, pad, mwin_padFaceSouth, false) &&
              Button(program, pad, mwin_padDpadUp, false) &&
              Button(program, pad, mwin_padGuide, false),
          "the standard buttons placed");
    CHECK(Axis(program, pad, mwin_padStickLeftY, -1.0f) &&
              Axis(program, pad, mwin_padTriggerRight, 0.5f),
          "a stick up, a trigger half in");
    CHECK(!Axis(program, pad, mwin_padTriggerLeft, 0.0f) &&
              !Axis(program, pad, mwin_padTriggerLeft, 0.25f),
          "the trigger held all along not posted again");
    CHECK(Button(program, program->raw, 2, true) && Button(program, program->raw, 39, true) &&
              Axis(program, program->raw, 0, 1.0f) && Axis(program, program->raw, 1, 0.25f) &&
              Axis(program, program->raw, 19, -0.5f),
          "raw controls by number, the last button and axis among them, in range");
    CHECK(mwinGamepad_SetRumble(context, pad, 1.0f, 0.5f, 200) == mwin_success &&
              mwinGamepad_SetRumble(context, pad, 0.0f, 0.0f, 0) == mwin_success &&
              Played("dual-rumble 1 0.5 200;reset"),
          "dual-rumble played, then reset");
    CHECK(mwinGamepad_SetRumble(context, program->raw, 1.0f, 1.0f, 100) == mwin_errorUnsupported,
          "no rumble without an actuator");
    CHECK(mwinGamepad_SetTriggerRumble(context, pad, 1.0f, 1.0f, 100) == mwin_errorUnsupported,
          "no trigger rumble without trigger-rumble");
    // The triggers outlast the grips by seconds, so a slow frame after
    // the grips' time still finds them playing.
    CHECK(mwinGamepad_SetTriggerRumble(context, program->triggers, 0.25f, 0.75f, 3000) ==
                  mwin_success &&
              LastTriggers(0.0f, 0.0f, 0.25f, 0.75f, 3000, 3000),
          "trigger rumble as trigger-rumble");
    CHECK(mwinGamepad_SetRumble(context, program->triggers, 1.0f, 0.5f, 100) == mwin_success &&
              LastTriggers(1.0f, 0.5f, 0.25f, 0.75f, 2950, 3000),
          "the grips' rumble played with the triggers' as one effect");
    program->triggeredMs = NowMs();
    Unstamped();
}

static void Advance(Program* program, mwinContext* context)
{
    switch (program->phase)
    {
    case phaseFound:
        CheckFound(program, context);
        break;
    case phaseMoved:
        CheckMoved(program, context);
        break;
    case phaseTriggers:
        // Past the grips' 100 ms, short of the triggers' 3000. The frame
        // after the grips' time replays the triggers with what is left of
        // theirs; on a loaded runner it can come hundreds of ms late.
        if (NowMs() - program->triggeredMs < 150.0)
        {
            return;
        }
        CHECK(LastTriggers(0.0f, 0.0f, 0.25f, 0.75f, 1, 2900),
              "the grips' time out, the triggers played on alone");
        CHECK(mwinGamepad_SetRumble(context, program->triggers, 1.0f, 0.5f, 0) == mwin_success &&
                  LastTriggers(0.0f, 0.0f, 0.25f, 0.75f, 1, 2900),
              "the grips stopped, the triggers played on alone");
        break;
    case phaseStill:
        CHECK(program->count == 0, "an unchanged timestamp posts nothing");
        Swap();
        break;
    default:
    {
        const mwinEvent* removed = Find(program, mwin_eventGamepadRemoved, 0);
        const mwinEvent* gone = Find(program, mwin_eventGamepadRemoved, 1);
        const mwinEvent* added = Find(program, mwin_eventGamepadAdded, 0);
        mwinGamepadInfo info;
        char name[MWIN_GAMEPAD_NAME_BYTES + 1] = "Plain Pad";
        memset(name + 9, '.', MWIN_GAMEPAD_NAME_BYTES - 9);
        name[MWIN_GAMEPAD_NAME_BYTES] = '\0';
        CHECK(
            removed != nullptr && gone != nullptr && added != nullptr &&
                Same(removed->data.gamepad, program->standard) &&
                Same(gone->data.gamepad, program->raw) && removed < added &&
                Named(context, added->data.gamepad, name, &info) && info.vendor == 0,
            "the swapped pad removed and the new one added, its name whole, the gone one removed");
        break;
    }
    }
    program->phase += 1;
}

static mwinResult Init(mwinContext* context, void* user)
{
    (void)context;
    (void)user;
    Install();
    return mwin_success;
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    program->count = 0;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success && program->count < MAX_RECORDS)
    {
        program->records[program->count++] = event;
    }
    Advance(program, context);
    return program->phase == phaseDone ? mwin_frameStop : mwin_frameContinue;
}

static void Quit(mwinContext* context, mwinResult status, void* user)
{
    (void)context;
    const Program* program = user;
    CHECK(status == mwin_success && program->phase == phaseDone, "every phase ran");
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
    def.context.limits.rawAxesPerGamepad = 20;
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
