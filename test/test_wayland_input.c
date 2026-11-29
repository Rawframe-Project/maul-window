// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The Wayland backend's input against the test compositor of
// wayland_server.h. The keyboard: keys with their codes, meanings and
// text (a space's too), the modifiers, repeat, a compose sequence (a
// dead key), a composed text longer than 64 bytes typed whole and one
// past the window's text room lost with a reset, a keymap that claims
// more than its file holds left out with the layout kept, so is one
// past MWIN_MAX_KEYMAP_BYTES from a sparse unsealed file, a keymap from
// an unsealed file, as older compositors send, taken, a change of
// layout group with its record and new meanings, and the reset when
// focus goes while a key is held. A released key repeats no more, a key
// without text types nothing, and a key pressed before the focus came
// and released while it is here leaves nothing to reset. The
// pointer: entering, the last motion of a frame, quick clicks counted,
// high-resolution wheel steps counted once, to the right too, an older
// compositor's discrete steps, a continuous distance to the right, two
// of the largest steps in one frame summed without overflow, and
// leaving with a button held reset; and a touch stroke, and more
// touches at once than the backend follows, the one past them lost with
// a reset in its place. The cursor: a
// shape through the cursor shape protocol, a cursor made from images on
// a surface of shared memory sized by a viewport, the default shape
// once it is destroyed, hiding, capture as a locked pointer with raw
// relative motion, confinement as a confined pointer, and release. The
// input method: enabling with the caret, a composition, its commit, a
// composition and a commit that are not UTF-8 repaired, and disabling.
// The frame the backend draws, as the compositor offers no server-side
// decorations: the window geometry with the caption, the caption and
// the margins a pixel each that a viewport stretches and the buttons
// drawn whole, and the caption moving the window, its close button, a
// resize edge and a double click, none of which reaches the program as
// pointer input.
// Skipped (exit status 77) without XDG_RUNTIME_DIR or xkb data.

#include "cursor_images.h"
#include "test_harness.h"
#include "wayland_server.h"

#include "maul-window/event.h"
#include "maul-window/input.h"

#include <linux/input-event-codes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define DEADLINE_NS 5000000000ull
#define MAX_RECORDS 256
// Touches at once, one more than the backend follows (wayland.h's
// MWIN_WAYLAND_TOUCHES).
#define MANY_TOUCHES 17
#define TEXT_BYTES   1024
// The window's text room, and composed texts within it and past it.
#define TEXT_ROOM 128
#define FIT_TEXT                                                                                   \
    "0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890"  \
    "123456789"
#define PAST_TEXT FIT_TEXT FIT_TEXT

typedef enum Phase
{
    phaseCreate,
    phaseKeys,
    phaseShift,
    phaseRepeat,
    phaseReleased,
    phaseArrow,
    phaseCompose,
    phaseComposeFit,
    phaseComposePast,
    phaseShortKeymap,
    phaseHugeKeymap,
    phaseUnsealedKeymap,
    phaseLayout,
    phaseLeave,
    phaseStray,
    phasePointerEnter,
    phaseMotion,
    phaseClicks,
    phaseWheel,
    phaseSideWheel,
    phaseDiscrete,
    phaseSideScroll,
    phaseHugeWheel,
    phaseTouch,
    phaseManyTouches,
    phaseShape,
    phaseImage,
    phaseShapeAgain,
    phaseImageAgain,
    phaseDestroyed,
    phaseHidden,
    phaseCaptured,
    phaseRaw,
    phaseConfined,
    phaseVisible,
    phasePointerLeave,
    phaseTextEnable,
    phaseCaretMoved,
    phasePreedit,
    phaseTextCommit,
    phaseBrokenPreedit,
    phaseBrokenCommit,
    phaseTextDisable,
    phaseFrame,
    phaseMove,
    phaseCloseButton,
    phaseResize,
    phaseDoubleClick,
    phaseDone,
} Phase;

typedef struct Program
{
    Server* server;
    Phase phase;
    uint64_t startNs;
    mwinWindowId window;
    mwinCursorId cursor;
    // The records since the phase began; their text is copied.
    mwinEvent records[MAX_RECORDS];
    int count;
    char text[TEXT_BYTES];
    uint32_t textLength;
    bool timedOut;
    // The frame part the pointer is on.
    struct wl_resource* part;
} Program;

static uint64_t NowNs(void)
{
    struct timespec now;
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec;
}

static void Collect(Program* program, mwinContext* context)
{
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success && program->count < MAX_RECORDS)
    {
        if (event.kind == mwin_eventTextInput &&
            program->textLength + event.data.text.length <= TEXT_BYTES)
        {
            memcpy(program->text + program->textLength, event.data.text.text,
                   event.data.text.length);
            program->textLength += event.data.text.length;
        }
        program->records[program->count++] = event;
    }
}

static int CountOf(const Program* program, mwinEventKind type, bool repeat)
{
    int count = 0;
    for (int i = 0; i < program->count; i++)
    {
        const mwinEvent* event = &program->records[i];
        count +=
            event->kind == type && (type != mwin_eventKeyDown || event->data.key.repeat == repeat);
    }
    return count;
}

// The repeats that came after a key's release.
static int RepeatsAfterRelease(const Program* program)
{
    bool released = false;
    int repeats = 0;
    for (int i = 0; i < program->count; i++)
    {
        const mwinEvent* event = &program->records[i];
        released = released || event->kind == mwin_eventKeyUp;
        repeats += released && event->kind == mwin_eventKeyDown && event->data.key.repeat;
    }
    return repeats;
}

static const mwinEvent* First(const Program* program, mwinEventKind type)
{
    for (int i = 0; i < program->count; i++)
    {
        if (program->records[i].kind == type)
        {
            return &program->records[i];
        }
    }
    return nullptr;
}

// The wheel's vertical detents in the records.
static float Turned(const Program* program)
{
    float turned = 0.0f;
    for (int i = 0; i < program->count; i++)
    {
        turned +=
            program->records[i].kind == mwin_eventWheel ? program->records[i].data.wheel.y : 0.0f;
    }
    return turned;
}

// The wheel's movement to the right in the phase's records.
static float TurnedRight(const Program* program)
{
    float turned = 0.0f;
    for (int i = 0; i < program->count; i++)
    {
        turned +=
            program->records[i].kind == mwin_eventWheel ? program->records[i].data.wheel.x : 0.0f;
    }
    return turned;
}

static bool TextIs(const Program* program, const char* text)
{
    return program->textLength == strlen(text) && memcmp(program->text, text, strlen(text)) == 0;
}

// Whether the compositor has seen what the frame asked of it.
static bool FrameReady(Phase phase, Shell shell)
{
    switch (phase)
    {
    case phaseFrame:
        return shell.parts == 6 && shell.geometry[1] == -28;
    case phaseMove:
        return shell.moves > 0;
    case phaseResize:
        return shell.resizeEdge != 0;
    default:
        return shell.maximizes > 0;
    }
}

// Whether the compositor has seen what a cursor phase asked for.
static bool CursorReady(Phase phase, Cursor cursor)
{
    switch (phase)
    {
    case phaseShape:
        return cursor.shape == WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT;
    case phaseImage:
    case phaseImageAgain:
        return cursor.surfaceShown;
    case phaseShapeAgain:
        return !cursor.surfaceShown && cursor.shape == WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT;
    case phaseHidden:
        return cursor.hides > 0;
    case phaseCaptured:
        return cursor.locked;
    case phaseConfined:
        return cursor.confined && !cursor.locked;
    default:
        return !cursor.locked && !cursor.confined;
    }
}

// Whether what the phase waits for has come.
static bool Ready(const Program* program)
{
    switch (program->phase)
    {
    case phaseCreate:
        return First(program, mwin_eventRequestCompleted) != nullptr;
    case phaseKeys:
    case phaseShift:
    case phaseCompose:
        return CountOf(program, mwin_eventKeyUp, false) >= (program->phase == phaseCompose ? 2 : 1);
    case phaseComposeFit:
    case phaseComposePast:
        return CountOf(program, mwin_eventKeyUp, false) >= 2;
    case phaseRepeat:
        return CountOf(program, mwin_eventKeyDown, true) >= 2;
    case phaseReleased:
    case phaseStray:
        // Long enough for several repeats, or the backend's reset.
        return CountOf(program, mwin_eventKeyUp, false) >= 1 &&
               NowNs() - program->startNs >= 150000000u;
    case phaseArrow:
    case phaseShortKeymap:
    case phaseHugeKeymap:
        return CountOf(program, mwin_eventKeyUp, false) >= 1;
    case phaseUnsealedKeymap:
    case phaseLayout:
        return First(program, mwin_eventKeyboardLayoutChanged) != nullptr;
    case phaseLeave:
        return First(program, mwin_eventInputStateReset) != nullptr;
    case phasePointerEnter:
        return First(program, mwin_eventCursorEntered) != nullptr;
    case phaseMotion:
        return First(program, mwin_eventCursorMoved) != nullptr;
    case phaseClicks:
        return CountOf(program, mwin_eventButtonUp, false) >= 2;
    case phaseWheel:
        return Turned(program) <= -1.0f;
    case phaseSideWheel:
    case phaseDiscrete:
    case phaseSideScroll:
    case phaseHugeWheel:
        return First(program, mwin_eventWheel) != nullptr;
    case phaseTouch:
        return First(program, mwin_eventTouchUp) != nullptr;
    case phaseManyTouches:
        return CountOf(program, mwin_eventTouchUp, false) >= MANY_TOUCHES - 1;
    case phaseDestroyed:
        // No request: the destroyed cursor's window shows the default.
        return ServerCursor(program->server).shape == WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT;
    case phaseShape:
    case phaseImage:
    case phaseShapeAgain:
    case phaseImageAgain:
    case phaseHidden:
    case phaseCaptured:
    case phaseConfined:
    case phaseVisible:
        return First(program, mwin_eventRequestCompleted) != nullptr &&
               CursorReady(program->phase, ServerCursor(program->server));
    case phaseRaw:
        return First(program, mwin_eventRawPointerDelta) != nullptr;
    case phasePointerLeave:
        return First(program, mwin_eventCursorLeft) != nullptr &&
               First(program, mwin_eventInputStateReset) != nullptr;
    case phaseTextEnable:
    case phaseTextDisable:
    {
        TextState text = ServerText(program->server);
        return First(program, mwin_eventRequestCompleted) != nullptr &&
               text.enabled == (program->phase == phaseTextEnable);
    }
    case phaseCaretMoved:
        return First(program, mwin_eventRequestCompleted) != nullptr &&
               ServerText(program->server).x == 30;
    case phasePreedit:
        return First(program, mwin_eventImePreedit) != nullptr;
    case phaseFrame:
    case phaseMove:
    case phaseResize:
    case phaseDoubleClick:
        return FrameReady(program->phase, ServerShell(program->server));
    case phaseCloseButton:
        return First(program, mwin_eventCloseRequested) != nullptr;
    case phaseTextCommit:
    case phaseBrokenCommit:
        return First(program, mwin_eventTextInput) != nullptr;
    case phaseBrokenPreedit:
        return First(program, mwin_eventImePreedit) != nullptr;
    default:
        return true;
    }
}

static void Press(Server* server, uint32_t evdev)
{
    ServerKey(server, evdev, true);
    ServerKey(server, evdev, false);
}

// Clicks a point of a frame part with a button.
static void ClickPart(Program* program, struct wl_resource* part, double x, double y,
                      uint32_t button)
{
    if (program->part != nullptr)
    {
        ServerPointerLeaveFrom(program->server, program->part);
    }
    program->part = part;
    ServerPointerEnterOn(program->server, part, x, y);
    ServerButton(program->server, button, true);
    ServerButton(program->server, button, false);
}

// The frame's phases.
static void AdvanceFrame(Program* program)
{
    Server* server = program->server;
    Shell shell = ServerShell(server);
    struct wl_resource* caption = ServerPartAt(server, 0, -28);
    struct wl_resource* buttons = ServerPartAt(server, 1280 - 3 * 28, -28);
    switch (program->phase)
    {
    case phaseFrame:
    {
        CHECK(shell.geometry[0] == 0 && shell.geometry[2] == 1280 && shell.geometry[3] == 748 &&
                  caption != nullptr,
              "the window geometry holds the caption above the content");
        SurfaceState drawn = ServerSurfaceOf(server, caption);
        CHECK(drawn.width == 1 && drawn.height == 1 && drawn.scale == 1 &&
                  drawn.destinationWidth == 1280 && drawn.destinationHeight == 28 &&
                  (drawn.pixel == 0xFFEBEBEBu || drawn.pixel == 0xFF2B2B2Bu),
              "the caption is a pixel of its color that its viewport stretches");
        drawn = ServerSurfaceOf(server, ServerPartAt(server, -6, -34));
        CHECK(drawn.width == 1 && drawn.height == 1 && drawn.pixel == 0 &&
                  drawn.destinationWidth == 6 && drawn.destinationHeight == 720 + 28 + 12,
              "a margin is a clear pixel that its viewport stretches");
        drawn = ServerSurfaceOf(server, buttons);
        CHECK(drawn.width == 3 * 28 && drawn.height == 28 && drawn.destinationWidth == 0,
              "the buttons are drawn whole, over the caption's right end");
        ClickPart(program, caption, 100.0, 10.0, BTN_LEFT);
        break;
    }
    case phaseMove:
        CHECK(First(program, mwin_eventCursorEntered) == nullptr &&
                  First(program, mwin_eventButtonDown) == nullptr,
              "the caption moves the window, and the program sees none of it");
        // The close button is the buttons' right one.
        ClickPart(program, buttons, 3 * 28 - 10.0, 10.0, BTN_LEFT);
        break;
    case phaseCloseButton:
        // The left margin reaches from above the caption to below the
        // content.
        ClickPart(program, ServerPartAt(server, -6, -34), 3.0, 400.0, BTN_LEFT);
        break;
    case phaseResize:
        CHECK(shell.resizeEdge == XDG_TOPLEVEL_RESIZE_EDGE_LEFT, "the left margin resizes");
        ClickPart(program, caption, 300.0, 10.0, BTN_LEFT);
        ServerButton(server, BTN_LEFT, true);
        ServerButton(server, BTN_LEFT, false);
        break;
    case phaseDoubleClick:
        CHECK(shell.maximizes == 1, "a double click on the caption maximizes");
        ServerPointerLeaveFrom(server, program->part);
        break;
    default:
        break;
    }
}

// The input method's phases.
static void AdvanceText(Program* program, mwinContext* context)
{
    const mwinEvent* preedit = First(program, mwin_eventImePreedit);
    switch (program->phase)
    {
    case phasePointerLeave:
        ServerTextEnter(program->server);
        CHECK(mwinWindow_RequestTextInputCaret(context, program->window,
                                               (mwinRect){10.0f, 20.0f, 1.0f, 16.0f},
                                               nullptr) == mwin_success &&
                  mwinWindow_RequestTextInput(context, program->window, true, nullptr) ==
                      mwin_success,
              "accept text");
        break;
    case phaseTextEnable:
    {
        TextState text = ServerText(program->server);
        CHECK(text.x == 10 && text.y == 20 && text.width == 1 && text.height == 16,
              "the input method knows where the caret is");
        CHECK(mwinWindow_RequestTextInputCaret(context, program->window,
                                               (mwinRect){30.0f, 40.0f, 2.0f, 16.0f},
                                               nullptr) == mwin_success,
              "the caret moved");
        break;
    }
    case phaseCaretMoved:
    {
        TextState text = ServerText(program->server);
        CHECK(text.enabled && text.enables == 1 && text.x == 30 && text.y == 40 &&
                  text.width == 2 && text.height == 16,
              "a moved caret is sent alone, without enabling again");
        // "kan", with the caret after it.
        ServerCompose(program->server, "\xE3\x81\x8B\xE3\x82\x93", 6, 6, nullptr);
        break;
    }
    case phasePreedit:
        CHECK(preedit->data.preedit.length == 6 && preedit->data.preedit.caret == 6 &&
                  preedit->data.preedit.segmentCount == 1 &&
                  preedit->data.preedit.segments[0].length == 6 &&
                  memcmp(preedit->data.preedit.text, "\xE3\x81\x8B\xE3\x82\x93", 6) == 0,
              "a composition, underlined, with its caret");
        ServerCompose(program->server, nullptr, 0, 0, "\xE6\xBC\xA2");
        break;
    case phaseTextDisable:
        break;
    case phaseTextCommit:
        CHECK(TextIs(program, "\xE6\xBC\xA2") && preedit != nullptr &&
                  preedit->data.preedit.length == 0 &&
                  First(program, mwin_eventTextInput) < preedit,
              "the commit, then the composition's end");
        // "ka" and a byte that is not UTF-8, as an input method may send.
        ServerCompose(program->server, "\xE3\x81\x8B\xFF", 4, 4, nullptr);
        break;
    case phaseBrokenPreedit:
        CHECK(preedit->data.preedit.length == 6 &&
                  memcmp(preedit->data.preedit.text, "\xE3\x81\x8B\xEF\xBF\xBD", 6) == 0,
              "a composition that is not UTF-8, repaired");
        ServerCompose(program->server, nullptr, 0, 0, "\xE6\xBC\xA2\xFF");
        break;
    case phaseBrokenCommit:
        CHECK(TextIs(program, "\xE6\xBC\xA2\xEF\xBF\xBD"),
              "committed text that is not UTF-8, repaired");
        CHECK(mwinWindow_RequestTextInput(context, program->window, false, nullptr) == mwin_success,
              "stop accepting text");
        break;
    default:
        AdvanceFrame(program);
        break;
    }
}

// The cursor's phases.
static void AdvanceCursor(Program* program, mwinContext* context)
{
    const mwinEvent* completed = First(program, mwin_eventRequestCompleted);
    bool done = completed != nullptr && completed->data.completion.outcome == mwin_outcomeDone;
    switch (program->phase)
    {
    case phaseShape:
    {
        CHECK(done, "the shape through the cursor shape protocol");
        mwinIconImage images[2];
        mwinCursorDef def = CursorImagesDef(images);
        CHECK(mwinCreateCursor(context, &def, &program->cursor) == mwin_success &&
                  mwinWindow_RequestCursorImage(context, program->window, program->cursor,
                                                nullptr) == mwin_success,
              "a cursor made from images");
        break;
    }
    case phaseImage:
    {
        Cursor cursor = ServerCursor(program->server);
        CHECK(done && cursor.surfaceShown && cursor.width == 16 && cursor.height == 16 &&
                  cursor.scale == 1 && cursor.destinationWidth == 16 &&
                  cursor.destinationHeight == 16 && cursor.hotspotX == 3 && cursor.hotspotY == 5 &&
                  cursor.pixel == 0xFFFF0000u,
              "the image for scale 1 in shared memory, its viewport and hotspot");
        CHECK(mwinWindow_RequestCursorShape(context, program->window, mwin_shapeText, nullptr) ==
                  mwin_success,
              "a shape again");
        break;
    }
    case phaseShapeAgain:
        CHECK(done, "the shape in the image's place");
        CHECK(mwinWindow_RequestCursorImage(context, program->window, program->cursor, nullptr) ==
                  mwin_success,
              "the image again");
        break;
    case phaseImageAgain:
        CHECK(done, "the image in the shape's place");
        CHECK(mwinDestroyCursor(context, program->cursor) == mwin_success, "destroyed");
        break;
    case phaseDestroyed:
        CHECK(mwinWindow_RequestCursorMode(context, program->window, mwin_cursorHidden, nullptr) ==
                  mwin_success,
              "hide");
        break;
    case phaseHidden:
        CHECK(done, "hidden with no cursor surface");
        CHECK(mwinWindow_RequestCursorMode(context, program->window, mwin_cursorCaptured,
                                           nullptr) == mwin_success,
              "capture");
        break;
    case phaseCaptured:
        CHECK(done, "captured as a locked pointer");
        ServerRelativeMotion(program->server, 3.0, -2.0);
        break;
    case phaseRaw:
    {
        const mwinEvent* delta = First(program, mwin_eventRawPointerDelta);
        CHECK(delta->data.delta.x == 3.0f && delta->data.delta.y == -2.0f,
              "raw deltas, before acceleration");
        CHECK(mwinWindow_RequestCursorMode(context, program->window, mwin_cursorConfined,
                                           nullptr) == mwin_success,
              "confine");
        break;
    case phaseConfined:
        CHECK(done, "confined as a confined pointer, the lock gone");
        CHECK(mwinWindow_RequestCursorMode(context, program->window, mwin_cursorVisible, nullptr) ==
                  mwin_success,
              "release");
        break;
    }
    case phaseVisible:
        CHECK(done, "released: the confinement goes");
        // Leaving with a button held, whose release will not come.
        ServerButton(program->server, BTN_LEFT, true);
        ServerPointerLeave(program->server);
        break;
    default:
        AdvanceText(program, context);
        break;
    }
}

// The pointer's and the touch screen's phases.
static void AdvancePointer(Program* program, mwinContext* context)
{
    Server* server = program->server;
    const mwinEvent* entered = First(program, mwin_eventCursorEntered);
    const mwinEvent* moved = First(program, mwin_eventCursorMoved);
    switch (program->phase)
    {
    case phasePointerEnter:
        CHECK(entered->data.pointer.position.x == 10.0f &&
                  entered->data.pointer.position.y == 20.0f,
              "the pointer enters where it is");
        ServerPointerMotion(server, 30.5, 40.25);
        break;
    case phaseMotion:
        CHECK(CountOf(program, mwin_eventCursorMoved, false) == 1 &&
                  moved->data.pointer.position.x == 30.5f &&
                  moved->data.pointer.position.y == 40.25f,
              "one motion per frame, the last");
        for (int i = 0; i < 2; i++)
        {
            ServerButton(server, BTN_LEFT, true);
            ServerButton(server, BTN_LEFT, false);
        }
        break;
    case phaseClicks:
    {
        const mwinEvent* second = nullptr;
        for (int i = 0; i < program->count; i++)
        {
            second =
                program->records[i].kind == mwin_eventButtonDown ? &program->records[i] : second;
        }
        const mwinEvent* first = First(program, mwin_eventButtonDown);
        CHECK(first != nullptr && first->data.pointer.button == mwin_mouseButtonLeft &&
                  first->data.pointer.clickCount == 1 && first->data.pointer.buttons == 1 &&
                  second != first && second->data.pointer.clickCount == 2,
              "a quick second click is a double click");
        ServerWheel(server, 60);
        ServerWheel(server, 60);
        break;
    }
    case phaseWheel:
        CHECK(Turned(program) == -1.0f,
              "two half steps toward the user make one detent, counted once");
        ServerAxisTurn(server, WL_POINTER_AXIS_HORIZONTAL_SCROLL, 120, 0, 15.0);
        break;
    case phaseSideWheel:
        CHECK(TurnedRight(program) == 1.0f && Turned(program) == 0.0f,
              "a high-resolution step to the right, not its distance");
        ServerAxisTurn(server, WL_POINTER_AXIS_VERTICAL_SCROLL, 0, 2, 10.0);
        break;
    case phaseDiscrete:
        CHECK(Turned(program) == -2.0f, "an older compositor's discrete steps, not its distance");
        ServerAxisTurn(server, WL_POINTER_AXIS_HORIZONTAL_SCROLL, 0, 0, 25.0);
        break;
    case phaseSideScroll:
        CHECK(TurnedRight(program) == 2.5f && Turned(program) == 0.0f,
              "a continuous distance to the right, in detents");
        ServerWheelTwice(server, INT32_MAX);
        break;
    case phaseHugeWheel:
        // Two steps of 2^31 - 1 120ths: about 35791394 detents, which a
        // float holds to within a few.
        CHECK(Turned(program) < -35791380.0f && Turned(program) > -35791410.0f,
              "two of the largest steps in a frame summed without overflow");
        ServerTouchStroke(server, 7);
        break;
    case phaseTouch:
    {
        const mwinEvent* down = First(program, mwin_eventTouchDown);
        const mwinEvent* motion = First(program, mwin_eventTouchMoved);
        const mwinEvent* up = First(program, mwin_eventTouchUp);
        CHECK(down != nullptr && motion != nullptr && down->data.touch.id == 7 &&
                  down->data.touch.position.y == 2.0f && motion->data.touch.position.x == 3.0f &&
                  up->data.touch.id == 7 && down->data.touch.pressure == -1.0f,
              "a touch goes down, moves and lifts");
        ServerTouchMany(server, MANY_TOUCHES);
        break;
    }
    case phaseManyTouches:
        CHECK(CountOf(program, mwin_eventTouchDown, false) == MANY_TOUCHES - 1 &&
                  CountOf(program, mwin_eventTouchUp, false) == MANY_TOUCHES - 1 &&
                  First(program, mwin_eventInputStateReset) != nullptr,
              "a touch past the ones followed is lost with a reset in its place");
        CHECK(mwinWindow_RequestCursorShape(context, program->window, mwin_shapeText, nullptr) ==
                  mwin_success,
              "a text cursor");
        break;
    default:
        AdvanceCursor(program, context);
        break;
    }
}

// Checks what the phase brought, and starts the next.
static void Advance(Program* program, mwinContext* context)
{
    Server* server = program->server;
    const mwinEvent* down = First(program, mwin_eventKeyDown);
    switch (program->phase)
    {
    case phaseCreate:
        ServerEnter(server);
        Press(server, KEY_A);
        break;
    case phaseKeys:
        CHECK(down != nullptr && down->data.key.code == mwin_codeKeyA &&
                  down->data.key.key == 'a' && !down->data.key.repeat &&
                  down->data.key.modifiers == 0 && TextIs(program, "a"),
              "a key, what it means, and its text");
        ServerModifiers(server, 1, 0);
        Press(server, KEY_A);
        break;
    case phaseShift:
        CHECK(down != nullptr && down->data.key.key == 'a' &&
                  (down->data.key.modifiers & mwin_modShift) != 0 && TextIs(program, "A"),
              "Shift changes the text, not the meaning");
        ServerModifiers(server, 0, 0);
        ServerKey(server, KEY_A, true);
        break;
    case phaseRepeat:
    {
        int repeats = CountOf(program, mwin_eventKeyDown, true);
        bool typed = program->textLength == (uint32_t)repeats + 1;
        for (uint32_t i = 0; i < program->textLength; i++)
        {
            typed = typed && program->text[i] == 'a';
        }
        CHECK(repeats >= 2 && typed, "a held key repeats, and each repeat types");
        ServerKey(server, KEY_A, false);
        break;
    }
    case phaseReleased:
        CHECK(RepeatsAfterRelease(program) == 0, "a released key repeats no more");
        Press(server, KEY_LEFT);
        break;
    case phaseArrow:
        CHECK(CountOf(program, mwin_eventKeyDown, false) == 1 &&
                  CountOf(program, mwin_eventTextInput, false) == 0,
              "a key without text types nothing");
        // us(intl): the apostrophe is a dead acute.
        Press(server, KEY_SPACE);
        Press(server, KEY_APOSTROPHE);
        Press(server, KEY_E);
        break;
    case phaseCompose:
        CHECK(TextIs(program, " \xC3\xA9"), "a space types, and a dead key composes");
        // The test's compose file: dead acute and x, 100 bytes.
        Press(server, KEY_APOSTROPHE);
        Press(server, KEY_X);
        break;
    case phaseComposeFit:
        CHECK(TextIs(program, FIT_TEXT) && First(program, mwin_eventInputStateReset) == nullptr,
              "a composed text of 100 bytes types whole");
        // Dead acute and q, 200 bytes, past the room.
        Press(server, KEY_APOSTROPHE);
        Press(server, KEY_Q);
        break;
    case phaseComposePast:
        CHECK(program->textLength == 0 && First(program, mwin_eventKeyDown) != nullptr &&
                  First(program, mwin_eventInputStateReset) > First(program, mwin_eventKeyDown),
              "a composed text past the window's text room is lost with a reset after its key");
        // A keymap that claims more than its file holds, then a key.
        ServerSendShortKeymap(server);
        Press(server, KEY_A);
        break;
    case phaseShortKeymap:
        CHECK(First(program, mwin_eventKeyboardLayoutChanged) == nullptr && TextIs(program, "a"),
              "a keymap that claims more than its file holds is left out, the layout kept");
        // A sparse unsealed file a byte past the bound, then a key.
        ServerSendSparseKeymap(server, MWIN_MAX_KEYMAP_BYTES + 1u);
        Press(server, KEY_A);
        break;
    case phaseHugeKeymap:
        CHECK(First(program, mwin_eventKeyboardLayoutChanged) == nullptr && TextIs(program, "a"),
              "a keymap past MWIN_MAX_KEYMAP_BYTES is left out, the layout kept");
        ServerSendUnsealedKeymap(server);
        break;
    case phaseUnsealedKeymap:
        // Taken from the library's own copy: the layout changes.
        ServerModifiers(server, 0, 1);
        break;
    case phaseLayout:
    {
        char name[64];
        size_t length = 0;
        CHECK(mwinContext_MapKeyCode(context, mwin_codeKeyY) == 'z' &&
                  mwinContext_GetKeyboardLayout(context, name, sizeof(name), &length) ==
                      mwin_success &&
                  length >= 6 && memcmp(name, "German", 6) == 0,
              "the second group is German");
        ServerKey(server, KEY_A, true);
        ServerLeave(server);
        break;
    }
    case phaseLeave:
        CHECK(CountOf(program, mwin_eventKeyUp, false) == 0, "no release comes alone");
        // A key held since before the focus came, released while it is
        // here: no key of the focus is held when it goes.
        ServerEnter(server);
        ServerKey(server, KEY_B, false);
        ServerLeave(server);
        break;
    case phaseStray:
        CHECK(First(program, mwin_eventInputStateReset) == nullptr,
              "a release of a key pressed before the focus came leaves nothing to reset");
        ServerPointerEnter(server, 10.0, 20.0);
        break;
    default:
        AdvancePointer(program, context);
        break;
    }
    program->phase += 1;
    program->count = 0;
    program->textLength = 0;
    program->startNs = NowNs();
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    mwinWindowDef def = mwinDefaultWindowDef();
    program->startNs = NowNs();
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
    else if (NowNs() - program->startNs > DEADLINE_NS)
    {
        program->timedOut = true;
        return mwin_frameStop;
    }
    else
    {
        struct timespec pause = {0, 500000};
        // hygiene: yields between frames; the wait ends on a report, within the deadline
        (void)nanosleep(&pause, nullptr);
    }
    return program->phase == phaseDone ? mwin_frameStop : mwin_frameContinue;
}

int main(void)
{
    const char* runtime = getenv("XDG_RUNTIME_DIR");
    Server server;
    if (runtime == nullptr || runtime[0] == '\0')
    {
        // hygiene: no Wayland display here is a skip, and CI requires one
        return 77;
    }
    if (!ServerStart(&server, "us,de", "intl,"))
    {
        printf("FAIL: the stand-in compositor did not start\n");
        return 1;
    }
    // Cursors made from images are sized by a viewport.
    ServerAddViewporter(&server);
    // The compose table of the locale, and two long sequences of the
    // test's.
    setenv("LANG", "en_US.UTF-8", 1);
    char compose[] = "/tmp/mwin-compose-XXXXXX";
    int file = mkstemp(compose);
    static const char sequences[] = "include \"%L\"\n"
                                    "<dead_acute> <x> : \"" FIT_TEXT "\"\n"
                                    "<dead_acute> <q> : \"" PAST_TEXT "\"\n";
    bool written = file >= 0 && write(file, sequences, sizeof(sequences) - 1) ==
                                    (ssize_t)(sizeof(sequences) - 1);
    if (file >= 0)
    {
        (void)close(file);
    }
    CHECK(written, "the compose file is written");
    setenv("XCOMPOSEFILE", compose, 1);
    Program program = {.server = &server};
    mwinAppDef def = mwinDefaultAppDef();
    def.context.limits.textBytesPerWindow = TEXT_ROOM;
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success, "the program runs on the test compositor");
    CHECK(!program.timedOut, "every phase completes in time");
    CHECK(program.phase == phaseDone, "every phase ran");
    ServerStop(&server);
    (void)unlink(compose);
    return s_failures == 0 ? 0 : 1;
}
