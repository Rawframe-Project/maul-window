// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The web backend's input in headless Chrome (test/web_runner.cjs),
// which types, moves the mouse, touches and draws with a pen as the test
// asks: a captured cursor refused before any gesture, keys with their
// codes, meanings and text, Shift, a repeat, a
// named key, a key another script gives a lone surrogate typing U+FFFD, the pointer entering and
// moving, a double click, a chord of two buttons, a button pressed off the canvas and let go over
// it, one held as the browser takes the mouse, the wheel, cursor shapes, a cursor made from
// images and let go when destroyed, a hidden cursor, no confinement, a touch, a pen, one that comes
// and leaves pressed, and a captured cursor with raw motion and a chord after a click.

#include "cursor_images.h"
#include "test_harness.h"
#include "web_js.h"

#include "maul-window/event.h"
#include "maul-window/native.h"

#include <string.h>

#define DEADLINE_MS 10000.0
#define MAX_RECORDS 128

typedef enum Phase
{
    phaseCreate,
    phaseRefused,
    phaseFocus,
    phaseKeys,
    phaseShift,
    phaseRepeat,
    phaseNamed,
    phaseLone,
    phasePointer,
    phaseClicks,
    phaseChord,
    phaseStray,
    phaseHeld,
    phaseWheel,
    phaseShape,
    phaseImage,
    phaseShapeAgain,
    phaseImageAgain,
    phaseHidden,
    phaseConfined,
    phaseTouch,
    phasePen,
    phasePenLeft,
    phaseClick,
    phaseCapture,
    phaseRaw,
    phaseRawChord,
    phaseRelease,
    phaseDone,
} Phase;

typedef struct Program
{
    Phase phase;
    double startMs;
    mwinWindowId window;
    mwinCursorId cursor;
    char selector[128];
    mwinEvent records[MAX_RECORDS];
    int count;
    char text[64];
    uint32_t textLength;
    // Whether the keyboard's layout was ever told as changed.
    bool layoutChanged;
    bool timedOut;
} Program;

EM_JS_DEPS(test_web_input, "$UTF8ToString");

// clang-format off
// Dispatches a press and release of A on the canvas whose key is a lone
// U+D800, as another script on the page can.
EM_JS(void, PressLone, (const char* selector), {
    const canvas = document.querySelector(UTF8ToString(selector));
    const key = String.fromCharCode(0xD800);
    for (const type of ['keydown', 'keyup']) {
        canvas.dispatchEvent(new KeyboardEvent(type, {code: 'KeyA', key, bubbles: true}));
    }
});

// Tells the canvas that the browser took the mouse, as it does when a
// drag of the page's begins.
EM_JS(void, TakeMouse, (const char* selector), {
    document.querySelector(UTF8ToString(selector))
        .dispatchEvent(new PointerEvent('pointercancel', {pointerType: 'mouse'}));
});

EM_JS(bool, CursorIs, (const char* selector, const char* cursor), {
    return document.querySelector(UTF8ToString(selector)).style.cursor === UTF8ToString(cursor);
});

// Whether the canvas's cursor is images as PNG, each with its scale,
// and the hotspot.
EM_JS(bool, CursorIsImages, (const char* selector), {
    const cursor = document.querySelector(UTF8ToString(selector)).style.cursor;
    const parts = cursor.split('data:image/png;base64,');
    return parts.length === 3 && parts[0] === 'image-set(url("' &&
        parts[1].endsWith('") 1x, url("') && parts[2].endsWith('") 2x) 3 5, auto');
});

// How many cursors made from images the page holds.
EM_JS(int, PageCursors, (const mwinContext* context), {
    const cursors = Module.mwinWeb.get(context).cursors;
    return cursors ? cursors.size : 0;
});
// clang-format on

static void Collect(Program* program, mwinContext* context)
{
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success && program->count < MAX_RECORDS)
    {
        if (event.kind == mwin_eventTextInput &&
            program->textLength + event.data.text.length <= sizeof(program->text))
        {
            memcpy(program->text + program->textLength, event.data.text.text,
                   event.data.text.length);
            program->textLength += event.data.text.length;
        }
        program->layoutChanged =
            program->layoutChanged || event.kind == mwin_eventKeyboardLayoutChanged;
        program->records[program->count++] = event;
    }
}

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

static bool TextIs(const Program* program, const char* text)
{
    return program->textLength == strlen(text) && memcmp(program->text, text, strlen(text)) == 0;
}

// Asks the runner for something, about the window's canvas where it
// names one.
static void Ask(const Program* program, const char* command, const char* rest)
{
    (void)printf("mwin-test: %s %s%s\n", command, rest[0] == ' ' ? program->selector : "", rest);
}

static bool Ready(const Program* program)
{
    switch (program->phase)
    {
    case phaseCreate:
        return Find(program, mwin_eventRequestCompleted, 0) != nullptr;
    case phaseFocus:
        return Find(program, mwin_eventFocusGained, 0) != nullptr;
    case phaseKeys:
    case phaseNamed:
    case phaseLone:
        return Find(program, mwin_eventKeyUp, 0) != nullptr;
    case phaseShift:
        return Find(program, mwin_eventKeyUp, 1) != nullptr;
    case phaseRepeat:
        return Find(program, mwin_eventKeyUp, 0) != nullptr;
    case phasePointer:
        return Find(program, mwin_eventCursorMoved, 0) != nullptr;
    case phaseClicks:
    case phaseChord:
    case phaseRawChord:
        return Find(program, mwin_eventButtonUp, 1) != nullptr;
    case phaseHeld:
        return Find(program, mwin_eventButtonDown, 0) != nullptr;
    case phaseStray:
    case phaseWheel:
        return Find(program, mwin_eventWheel, 0) != nullptr;
    case phaseTouch:
        return Find(program, mwin_eventTouchUp, 0) != nullptr;
    case phasePen:
    case phasePenLeft:
        return Find(program, mwin_eventPenUp, 0) != nullptr;
    case phaseClick:
        return Find(program, mwin_eventButtonUp, 0) != nullptr;
    case phaseRaw:
        return Find(program, mwin_eventRawPointerDelta, 0) != nullptr;
    default:
        return Find(program, mwin_eventRequestCompleted, 0) != nullptr;
    }
}

// The keyboard's phases.
static void AdvanceKeys(Program* program, mwinContext* context)
{
    const mwinEvent* down = Find(program, mwin_eventKeyDown, 0);
    switch (program->phase)
    {
    case phaseFocus:
        Ask(program, "key", "KeyA");
        break;
    case phaseKeys:
        CHECK(down != nullptr && down->data.key.code == mwin_codeKeyA &&
                  down->data.key.key == 'a' && !down->data.key.repeat && TextIs(program, "a"),
              "a key, what it means, and its text");
        CHECK(mwinContext_MapKeyCode(context, mwin_codeKeyQ) == 'q' &&
                  mwinContext_MapKeyCode(context, mwin_codeEscape) ==
                      (MWIN_KEY_NAMED | mwin_codeEscape),
              "what keys mean in the layout");
        Ask(program, "down", "ShiftLeft");
        Ask(program, "key", "KeyA");
        Ask(program, "up", "ShiftLeft");
        break;
    case phaseShift:
    {
        const mwinEvent* a = Find(program, mwin_eventKeyDown, 1);
        CHECK(down->data.key.code == mwin_codeShiftLeft && a != nullptr &&
                  a->data.key.code == mwin_codeKeyA && a->data.key.key == 'a' &&
                  (a->data.key.modifiers & mwin_modShift) != 0 && TextIs(program, "A"),
              "Shift changes the text, not the meaning");
        Ask(program, "down", "KeyA");
        Ask(program, "down", "KeyA");
        Ask(program, "up", "KeyA");
        break;
    }
    case phaseRepeat:
        CHECK(Find(program, mwin_eventKeyDown, 1) != nullptr && !down->data.key.repeat &&
                  Find(program, mwin_eventKeyDown, 1)->data.key.repeat && TextIs(program, "aa"),
              "a repeat, typing again");
        Ask(program, "key", "Enter");
        break;
    case phaseNamed:
        CHECK(down != nullptr && down->data.key.key == (MWIN_KEY_NAMED | mwin_codeEnter) &&
                  program->textLength == 0,
              "a named key, typing nothing");
        PressLone(program->selector);
        break;
    default:
        CHECK(TextIs(program, "\xEF\xBF\xBD"),
              "a key whose character is a lone surrogate types U+FFFD");
        Ask(program, "move", " 100 50");
        break;
    }
}

// The pointer's and the cursor's phases.
static void AdvancePointer(Program* program, mwinContext* context)
{
    const mwinEvent* completed = Find(program, mwin_eventRequestCompleted, 0);
    mwinOutcome outcome = completed != nullptr ? completed->data.completion.outcome : 0;
    switch (program->phase)
    {
    case phasePointer:
    {
        const mwinEvent* moved = Find(program, mwin_eventCursorMoved, 0);
        CHECK(Find(program, mwin_eventCursorEntered, 0) != nullptr &&
                  moved->data.pointer.position.x == 100.0f &&
                  moved->data.pointer.position.y == 50.0f,
              "the pointer enters and moves in CSS pixels");
        for (int i = 0; i < 2; i++)
        {
            Ask(program, "press", "left");
            Ask(program, "release", "left");
        }
        break;
    }
    case phaseClicks:
        CHECK(Find(program, mwin_eventButtonDown, 0)->data.pointer.clickCount == 1 &&
                  Find(program, mwin_eventButtonDown, 1)->data.pointer.clickCount == 2 &&
                  Find(program, mwin_eventButtonDown, 0)->data.pointer.button ==
                      mwin_mouseButtonLeft &&
                  Find(program, mwin_eventButtonDown, 0)->data.pointer.buttons == 1 &&
                  Find(program, mwin_eventButtonUp, 1)->data.pointer.buttons == 0,
              "a quick second click is a double click");
        // The right button pressed and let go while the left is held.
        Ask(program, "press", "left");
        Ask(program, "press", "right");
        Ask(program, "release", "right");
        Ask(program, "release", "left");
        break;
    case phaseChord:
    {
        const mwinEvent* first = Find(program, mwin_eventButtonDown, 0);
        const mwinEvent* second = Find(program, mwin_eventButtonDown, 1);
        const mwinEvent* letGo = Find(program, mwin_eventButtonUp, 0);
        const mwinEvent* last = Find(program, mwin_eventButtonUp, 1);
        CHECK(first->data.pointer.button == mwin_mouseButtonLeft && second != nullptr &&
                  second->data.pointer.button == mwin_mouseButtonRight && first < second &&
                  second < letGo && letGo->data.pointer.button == mwin_mouseButtonRight &&
                  last->data.pointer.button == mwin_mouseButtonLeft,
              "a chord: right pressed and let go while left is held");
        // The wheel turns last, once the release was handled.
        Ask(program, "move", " 600 400");
        Ask(program, "press", "left");
        Ask(program, "move", " 100 50");
        Ask(program, "release", "left");
        Ask(program, "wheel", "0 200");
        break;
    }
    case phaseStray:
        CHECK(Find(program, mwin_eventCursorMoved, 0) != nullptr &&
                  Find(program, mwin_eventButtonDown, 0) == nullptr &&
                  Find(program, mwin_eventButtonUp, 0) == nullptr,
              "a button pressed off the canvas, let go over it: no release");
        Ask(program, "press", "left");
        break;
    case phaseHeld:
        TakeMouse(program->selector);
        // The protocol's deltas are in device pixels: 200 at the runner's
        // ratio of 2 is 100 CSS pixels, a detent.
        Ask(program, "release", "left");
        Ask(program, "wheel", "0 200");
        break;
    case phaseWheel:
        CHECK(Find(program, mwin_eventInputStateReset, 0) != nullptr &&
                  Find(program, mwin_eventInputStateReset, 1) == nullptr &&
                  Find(program, mwin_eventButtonUp, 0) == nullptr,
              "a button held as the mouse is taken: one reset, and no release after it");
        CHECK(Find(program, mwin_eventWheel, 0)->data.wheel.y == -1.0f &&
                  Find(program, mwin_eventWheel, 0)->data.wheel.x == 0.0f,
              "a detent toward the user");
        CHECK(mwinWindow_RequestCursorShape(context, program->window, mwin_shapeText, nullptr) ==
                  mwin_success,
              "a text cursor");
        break;
    case phaseShape:
    {
        CHECK(outcome == mwin_outcomeDone && CursorIs(program->selector, "text"),
              "the text cursor over the canvas");
        mwinIconImage images[2];
        mwinCursorDef def = CursorImagesDef(images);
        CHECK(mwinCreateCursor(context, &def, &program->cursor) == mwin_success &&
                  mwinWindow_RequestCursorImage(context, program->window, program->cursor,
                                                nullptr) == mwin_success,
              "a cursor made from images");
        break;
    }
    case phaseImage:
        CHECK(outcome == mwin_outcomeDone && CursorIsImages(program->selector),
              "the images as PNG in an image-set, with the hotspot");
        CHECK(mwinWindow_RequestCursorShape(context, program->window, mwin_shapeText, nullptr) ==
                  mwin_success,
              "a shape again");
        break;
    case phaseShapeAgain:
        CHECK(outcome == mwin_outcomeDone && CursorIs(program->selector, "text"),
              "the shape in the image's place");
        CHECK(mwinWindow_RequestCursorImage(context, program->window, program->cursor, nullptr) ==
                  mwin_success,
              "the images again");
        break;
    case phaseImageAgain:
        CHECK(outcome == mwin_outcomeDone && CursorIsImages(program->selector),
              "the images in the shape's place");
        CHECK(PageCursors(context) == 1 &&
                  mwinDestroyCursor(context, program->cursor) == mwin_success &&
                  CursorIs(program->selector, "default") && PageCursors(context) == 0,
              "destroyed, the default shape and the page's images let go");
        CHECK(mwinWindow_RequestCursorMode(context, program->window, mwin_cursorHidden, nullptr) ==
                  mwin_success,
              "hide");
        break;
    case phaseHidden:
        CHECK(outcome == mwin_outcomeDone && CursorIs(program->selector, "none"), "hidden");
        CHECK(mwinWindow_RequestCursorMode(context, program->window, mwin_cursorConfined,
                                           nullptr) == mwin_success,
              "confine");
        break;
    default:
        CHECK(outcome == mwin_outcomeUnsupported, "a page cannot confine the pointer");
        Ask(program, "touch", " 50 60");
        break;
    }
}

// The captured cursor's phases: a click first, the user's gesture the
// browser asks for.
static void AdvanceCapture(Program* program, mwinContext* context)
{
    const mwinEvent* completed = Find(program, mwin_eventRequestCompleted, 0);
    mwinOutcome outcome = completed != nullptr ? completed->data.completion.outcome : 0;
    switch (program->phase)
    {
    case phaseClick:
        CHECK(mwinWindow_RequestCursorMode(context, program->window, mwin_cursorCaptured,
                                           nullptr) == mwin_success,
              "capture");
        break;
    case phaseCapture:
        CHECK(outcome == mwin_outcomeDone, "the pointer locked");
        Ask(program, "move", " 110 45");
        break;
    case phaseRaw:
    {
        const mwinEvent* delta = Find(program, mwin_eventRawPointerDelta, 0);
        CHECK(delta->data.delta.x == 10.0f && delta->data.delta.y == -5.0f &&
                  Find(program, mwin_eventCursorMoved, 0) == nullptr,
              "raw motion while captured, no cursor");
        // Aiming with the right button, firing with the left.
        Ask(program, "press", "right");
        Ask(program, "press", "left");
        Ask(program, "release", "left");
        Ask(program, "release", "right");
        break;
    }
    case phaseRawChord:
    {
        const mwinEvent* aimed = Find(program, mwin_eventButtonDown, 0);
        const mwinEvent* fired = Find(program, mwin_eventButtonDown, 1);
        const mwinEvent* letGo = Find(program, mwin_eventButtonUp, 0);
        const mwinEvent* last = Find(program, mwin_eventButtonUp, 1);
        CHECK(aimed != nullptr && fired != nullptr && aimed < fired && fired < letGo &&
                  aimed->data.pointer.button == mwin_mouseButtonRight &&
                  fired->data.pointer.button == mwin_mouseButtonLeft &&
                  letGo->data.pointer.button == mwin_mouseButtonLeft &&
                  last->data.pointer.button == mwin_mouseButtonRight &&
                  Find(program, mwin_eventCursorMoved, 0) == nullptr,
              "a chord while captured: left pressed and let go while right is held");
        CHECK(mwinWindow_RequestCursorMode(context, program->window, mwin_cursorVisible, nullptr) ==
                  mwin_success,
              "release");
        break;
    }
    default:
        // The destroyed cursor left the default shape.
        CHECK(outcome == mwin_outcomeDone && CursorIs(program->selector, "default"),
              "released: the shape again");
        break;
    }
}

static void CheckPen(const Program* program)
{
    const mwinEvent* pressed = Find(program, mwin_eventPenButtonDown, 0);
    const mwinEvent* down = Find(program, mwin_eventPenDown, 0);
    const mwinEvent* released = Find(program, mwin_eventPenButtonUp, 0);
    CHECK(pressed != nullptr && pressed->data.pen.button == mwin_penButtonBarrel &&
              (pressed->data.pen.flags & mwin_penContact) == 0 &&
              (pressed->data.pen.flags & mwin_penBarrel) != 0,
          "the barrel button, the pen hovering");
    CHECK(down != nullptr && released != nullptr && pressed < down && down < released &&
              (released->data.pen.flags & mwin_penBarrel) == 0,
          "pressed before the tip comes down, let go after");
    CHECK(down != nullptr && down->data.pen.pressure == 0.25f && down->data.pen.tiltX == 30.0f &&
              down->data.pen.tiltY == -15.0f &&
              down->data.pen.flags == (mwin_penContact | mwin_penBarrel) &&
              down->data.pen.position.x == 200.0f,
          "the pen down with its pressure and tilt");
    CHECK(Find(program, mwin_eventPenButtonUp, 0) != nullptr &&
              (Find(program, mwin_eventPenUp, 0)->data.pen.flags & mwin_penContact) == 0,
          "the pen up, its button let go");
}

static void CheckPenLeft(const Program* program)
{
    const mwinEvent* down = Find(program, mwin_eventPenDown, 0);
    const mwinEvent* released = Find(program, mwin_eventPenButtonUp, 0);
    const mwinEvent* up = Find(program, mwin_eventPenUp, 0);
    CHECK(down != nullptr && down->data.pen.flags == (mwin_penContact | mwin_penBarrel) &&
              down->data.pen.position.x == 200.0f,
          "a pen that comes over the canvas pressed: down, its button held");
    CHECK(down != nullptr && released != nullptr && down < released && released < up &&
              up->data.pen.flags == 0 && up->data.pen.pressure == 0.0f &&
              up->data.pen.position.x == 600.0f,
          "then its button let go and its tip lifted as it leaves");
}

static void AdvanceContacts(Program* program)
{
    if (program->phase == phaseTouch)
    {
        const mwinEvent* down = Find(program, mwin_eventTouchDown, 0);
        const mwinEvent* moved = Find(program, mwin_eventTouchMoved, 0);
        const mwinEvent* up = Find(program, mwin_eventTouchUp, 0);
        CHECK(down != nullptr && down->data.touch.position.x == 50.0f &&
                  down->data.touch.position.y == 60.0f && down->data.touch.pressure == 0.5f,
              "a touch down where it lands, with its pressure");
        CHECK(down != nullptr && moved != nullptr && moved->data.touch.id == down->data.touch.id &&
                  moved->data.touch.position.x == 60.0f && up->data.touch.id == down->data.touch.id,
              "the touch moves and lifts, the same id");
        CHECK(Find(program, mwin_eventButtonDown, 0) == nullptr, "no mouse made of the touch");
        Ask(program, "pen", " 200 150");
    }
    else if (program->phase == phasePen)
    {
        CheckPen(program);
        Ask(program, "across", " 200 150 600 400");
    }
    else
    {
        CheckPenLeft(program);
        Ask(program, "click", " 100 50");
    }
}

static void Advance(Program* program, mwinContext* context)
{
    if (program->phase == phaseCreate)
    {
        mwinNativeHandles handles;
        CHECK(mwinWindow_GetNativeHandles(context, program->window, &handles) == mwin_success &&
                  handles.handles.web.selectorLength < sizeof(program->selector),
              "the canvas");
        memcpy(program->selector, handles.handles.web.selector, handles.handles.web.selectorLength);
        program->selector[handles.handles.web.selectorLength] = '\0';
        // Before any input: no gesture the browser would take.
        CHECK(mwinWindow_RequestCursorMode(context, program->window, mwin_cursorCaptured,
                                           nullptr) == mwin_success,
              "capture with no gesture");
    }
    else if (program->phase == phaseRefused)
    {
        const mwinEvent* completed = Find(program, mwin_eventRequestCompleted, 0);
        CHECK(completed->data.completion.outcome == mwin_outcomeDenied,
              "the pointer not locked without a gesture");
        CHECK(mwinWindow_RequestFocus(context, program->window, nullptr) == mwin_success, "focus");
    }
    else if (program->phase <= phaseLone)
    {
        AdvanceKeys(program, context);
    }
    else if (program->phase <= phaseConfined)
    {
        AdvancePointer(program, context);
    }
    else if (program->phase <= phasePenLeft)
    {
        AdvanceContacts(program);
    }
    else
    {
        AdvanceCapture(program, context);
    }
    program->phase += 1;
    program->count = 0;
    program->textLength = 0;
    program->startMs = mwinWebNow();
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){320.0f, 200.0f};
    program->startMs = mwinWebNow();
    return mwinCreateWindow(context, &def, &program->window, nullptr);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    Collect(program, context);
    if (Ready(program))
    {
        Advance(program, context);
    }
    else if (mwinWebNow() - program->startMs > DEADLINE_MS)
    {
        (void)printf("timed out in phase %d\n", (int)program->phase);
        for (int i = 0; i < program->count; i++)
        {
            (void)printf("  record %d\n", (int)program->records[i].kind);
        }
        program->timedOut = true;
        return mwin_frameStop;
    }
    return program->phase == phaseDone ? mwin_frameStop : mwin_frameContinue;
}

static void Quit(mwinContext* context, mwinResult status, void* user)
{
    (void)context;
    const Program* program = user;
    CHECK(status == mwin_success, "init succeeded");
    CHECK(!program->timedOut && program->phase == phaseDone, "every phase ran in time");
    CHECK(!program->layoutChanged, "the layout, read at start, not told as a change");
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
