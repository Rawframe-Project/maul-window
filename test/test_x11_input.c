// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The X11 backend's input against a real X server (Xvfb in CI), driven
// through XTEST from a connection of the test's own: keys with their
// codes, meanings and text, Shift, a compose sequence of the test's
// typing 100 bytes whole and another past the window's text room lost
// with a reset, the X server's repeats, the pointer
// entering and moving, a double click with the buttons held, the
// wheel's buttons up and to the sides, the back button and a tenth one
// left out, cursor shapes other than the default, a cursor made from
// images as XFixes reads it back, a hidden cursor, a confined one whose
// grab another client then meets and that left the pointer where it
// was, and a captured one kept in the middle, with XInput 2's raw
// motion, which the library selects on the root only while the cursor
// is captured, as the X server reports the library's selection. Every
// record of a key, text, the pointer or raw motion is timed from the X
// server's stamp no earlier than the test began, less the stamp's
// millisecond, and no later than the program reads it, though the
// backend reads the clock once a pump. Without DISPLAY the test is
// skipped (exit status 77).

#include "cursor_images.h"
#include "test_harness.h"
#include "x11_display.h"

#include "maul-window/event.h"
#include "maul-window/input.h"
#include "maul-window/native.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <xcb/xcb.h>
#include <xcb/xfixes.h>
#include <xcb/xinput.h>
#include <xcb/xtest.h>

#define DEADLINE_NS 5000000000ull
#define MAX_RECORDS 256

// X11 key codes on a US layout: evdev codes plus 8.
#define KEYCODE_A         38
#define KEYCODE_SHIFT_L   50
#define KEYCODE_Q         24
#define KEYCODE_X         53
#define KEYCODE_BACKSLASH 51

// The window's text room, and composed texts within it and past it.
#define TEXT_ROOM 128
#define FIT_TEXT                                                                                   \
    "0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890"  \
    "123456789"
#define PAST_TEXT FIT_TEXT FIT_TEXT

typedef enum Phase
{
    phaseCreate,
    phaseFocus,
    phaseKeys,
    phaseShift,
    phaseComposeFit,
    phaseComposePast,
    phaseRepeat,
    phasePointer,
    phaseClicks,
    phaseWheel,
    phaseSideWheel,
    phaseBack,
    phaseShape,
    phaseImage,
    phaseShapeAgain,
    phaseImageAgain,
    phaseDestroyed,
    phaseConfine,
    phaseRelease,
    phaseCapture,
    phaseRaw,
    phaseUncapture,
    phaseDone,
} Phase;

typedef struct Program
{
    xcb_connection_t* connection;
    xcb_window_t root;
    Phase phase;
    uint64_t startNs;
    mwinWindowId window;
    mwinCursorId cursor;
    mwinEvent records[MAX_RECORDS];
    int count;
    char text[256];
    uint32_t textLength;
    // The size and hotspot of the cursor the window shows by default.
    uint64_t defaultGlyph;
    // When the test began, and whether every input record's time lay
    // between that and its reading.
    uint64_t beganNs;
    bool timesWithin;
    bool timedOut;
} Program;

static uint64_t NowNs(void)
{
    struct timespec now;
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec;
}

static void Fake(Program* program, uint8_t type, uint8_t detail, int16_t x, int16_t y)
{
    xcb_test_fake_input(program->connection, type, detail, XCB_CURRENT_TIME, program->root, x, y,
                        0);
    xcb_flush(program->connection);
}

// Presses and releases a key.
static void Tap(Program* program, uint8_t keycode)
{
    Fake(program, XCB_KEY_PRESS, keycode, 0, 0);
    Fake(program, XCB_KEY_RELEASE, keycode, 0, 0);
}

// Whether the library has raw motion selected on the root, as the X
// server reports it. The server tells a client only its own
// selections, so the request goes on the library's connection.
static bool RawMotionSelected(const Program* program, mwinContext* context)
{
    mwinNativeHandles handles;
    if (mwinWindow_GetNativeHandles(context, program->window, &handles) != mwin_success)
    {
        return false;
    }
    xcb_connection_t* connection = handles.handles.x11.connection;
    xcb_input_xi_get_selected_events_reply_t* reply = xcb_input_xi_get_selected_events_reply(
        connection, xcb_input_xi_get_selected_events(connection, program->root), nullptr);
    bool selected = false;
    xcb_input_event_mask_iterator_t masks =
        reply != nullptr ? xcb_input_xi_get_selected_events_masks_iterator(reply)
                         : (xcb_input_event_mask_iterator_t){0};
    for (; reply != nullptr && masks.rem > 0; xcb_input_event_mask_next(&masks))
    {
        const uint32_t* mask = xcb_input_event_mask_mask(masks.data);
        selected = selected || (masks.data->deviceid == XCB_INPUT_DEVICE_ALL_MASTER &&
                                masks.data->mask_len > 0 &&
                                (mask[0] & XCB_INPUT_XI_EVENT_MASK_RAW_MOTION) != 0);
    }
    free(reply);
    return selected;
}

// Sends the window a core press and release of a button, as another
// program can.
static void Send(Program* program, mwinContext* context, uint8_t detail)
{
    mwinNativeHandles handles;
    CHECK(mwinWindow_GetNativeHandles(context, program->window, &handles) == mwin_success,
          "the X window");
    xcb_window_t window = (xcb_window_t)handles.handles.x11.window;
    for (uint8_t type = XCB_BUTTON_PRESS; type <= XCB_BUTTON_RELEASE; type++)
    {
        union
        {
            xcb_button_press_event_t press;
            char bytes[32];
        } event = {0};
        event.press.response_type = type;
        event.press.detail = detail;
        event.press.root = program->root;
        event.press.event = window;
        event.press.same_screen = 1;
        xcb_send_event(program->connection, 0, window, XCB_EVENT_MASK_NO_EVENT, event.bytes);
    }
    xcb_flush(program->connection);
}

static void Collect(Program* program, mwinContext* context)
{
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success && program->count < MAX_RECORDS)
    {
        // Keys, text, the pointer and raw motion: the kinds the X server
        // stamps.
        if (event.kind >= mwin_eventKeyDown && event.kind <= mwin_eventRawPointerDelta &&
            (event.timeNs + 1000000u < program->beganNs || event.timeNs > NowNs()))
        {
            (void)printf("a record of kind %d timed %llu, past [%llu, now]\n", (int)event.kind,
                         (unsigned long long)event.timeNs, (unsigned long long)program->beganNs);
            program->timesWithin = false;
        }
        if (event.kind == mwin_eventTextInput &&
            program->textLength + event.data.text.length <= sizeof(program->text))
        {
            memcpy(program->text + program->textLength, event.data.text.text,
                   event.data.text.length);
            program->textLength += event.data.text.length;
        }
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

static int CountRepeats(const Program* program)
{
    int repeats = 0;
    for (int i = 0; i < program->count; i++)
    {
        repeats +=
            program->records[i].kind == mwin_eventKeyDown && program->records[i].data.key.repeat;
    }
    return repeats;
}

// Whether another client can grab the pointer now.
static bool CanGrab(Program* program)
{
    xcb_grab_pointer_reply_t* reply = xcb_grab_pointer_reply(
        program->connection,
        xcb_grab_pointer(program->connection, 0, program->root, 0, XCB_GRAB_MODE_ASYNC,
                         XCB_GRAB_MODE_ASYNC, XCB_NONE, XCB_NONE, XCB_CURRENT_TIME),
        nullptr);
    bool grabbed = reply != nullptr && reply->status == XCB_GRAB_STATUS_SUCCESS;
    free(reply);
    if (grabbed)
    {
        // A round trip: the X server has let the grab go before the
        // program's next grab can meet it.
        xcb_ungrab_pointer(program->connection, XCB_CURRENT_TIME);
        free(xcb_get_input_focus_reply(program->connection,
                                       xcb_get_input_focus(program->connection), nullptr));
    }
    return grabbed;
}

// Whether another client can grab the pointer within half a second: the
// X server serves its clients in its own order, so it may meet the
// test's grab before the program's ungrab, sent first.
static bool CanGrabSoon(Program* program)
{
    for (int i = 0; i < 100; i++)
    {
        if (CanGrab(program))
        {
            return true;
        }
        struct timespec pause = {0, 5000000};
        // hygiene: polls the X server, which another client's ungrab reaches later
        (void)nanosleep(&pause, nullptr);
    }
    return false;
}

// Whether the X server shows the red image, by XFixes.
// The size and hotspot of the cursor shown.
static uint64_t Glyph(const Program* program)
{
    xcb_xfixes_get_cursor_image_reply_t* reply = xcb_xfixes_get_cursor_image_reply(
        program->connection, xcb_xfixes_get_cursor_image(program->connection), nullptr);
    uint64_t glyph = reply != nullptr
                         ? (uint64_t)reply->width << 48 | (uint64_t)reply->height << 32 |
                               (uint64_t)reply->xhot << 16 | reply->yhot
                         : 0;
    free(reply);
    return glyph;
}

// Whether the cursor shown is another than the default, soon: the X
// server takes the program's requests and the test's in either order.
static bool ShowsOtherSoon(const Program* program)
{
    for (int i = 0; i < 100; i++)
    {
        if (Glyph(program) != program->defaultGlyph)
        {
            return true;
        }
        struct timespec pause = {0, 5000000};
        // hygiene: polls the X server until the cursor's glyph changes
        (void)nanosleep(&pause, nullptr);
    }
    return false;
}

// Whether the pointer is at a place of the root window, soon.
static bool PointerAtSoon(const Program* program, int16_t x, int16_t y)
{
    for (int i = 0; i < 100; i++)
    {
        xcb_query_pointer_reply_t* pointer = xcb_query_pointer_reply(
            program->connection, xcb_query_pointer(program->connection, program->root), nullptr);
        bool there = pointer != nullptr && pointer->root_x == x && pointer->root_y == y;
        free(pointer);
        if (there)
        {
            return true;
        }
        struct timespec pause = {0, 5000000};
        // hygiene: polls the X server until the pointer is where XTEST put it
        (void)nanosleep(&pause, nullptr);
    }
    return false;
}

static bool ShowsRed(Program* program)
{
    xcb_xfixes_get_cursor_image_reply_t* reply = xcb_xfixes_get_cursor_image_reply(
        program->connection, xcb_xfixes_get_cursor_image(program->connection), nullptr);
    bool red = reply != nullptr && reply->width == 16 && reply->height == 16 && reply->xhot == 3 &&
               reply->yhot == 5 &&
               xcb_xfixes_get_cursor_image_cursor_image(reply)[0] == 0xFFFF0000u;
    free(reply);
    return red;
}

// Whether the X server comes to show the red image, or not, within half
// a second: the program's requests and the test's go apart.
static bool ShowsRedSoon(Program* program, bool red)
{
    for (int i = 0; i < 100; i++)
    {
        if (ShowsRed(program) == red)
        {
            return true;
        }
        struct timespec pause = {0, 5000000};
        // hygiene: polls the X server until the window's pixels change
        (void)nanosleep(&pause, nullptr);
    }
    return false;
}

static bool Ready(const Program* program)
{
    switch (program->phase)
    {
    case phaseCreate:
        return Find(program, mwin_eventShown, 0) != nullptr;
    case phaseFocus:
        return Find(program, mwin_eventFocusGained, 0) != nullptr;
    case phaseKeys:
    case phaseShift:
        return Find(program, mwin_eventKeyUp, program->phase == phaseShift ? 1 : 0) != nullptr;
    case phaseComposeFit:
    case phaseComposePast:
        return Find(program, mwin_eventKeyUp, 1) != nullptr;
    case phaseRepeat:
        return CountRepeats(program) >= 2;
    case phasePointer:
        return Find(program, mwin_eventCursorMoved, 0) != nullptr;
    case phaseClicks:
        return Find(program, mwin_eventButtonUp, 1) != nullptr;
    case phaseWheel:
        return Find(program, mwin_eventWheel, 0) != nullptr;
    case phaseSideWheel:
        return Find(program, mwin_eventWheel, 1) != nullptr;
    case phaseBack:
        return Find(program, mwin_eventButtonUp, 0) != nullptr;
    case phaseRaw:
        return Find(program, mwin_eventRawPointerDelta, 0) != nullptr;
    case phaseDestroyed:
        // Frames have run, and the backend has sent what it does.
        return NowNs() - program->startNs > 50000000u;
    default:
        return Find(program, mwin_eventRequestCompleted, 0) != nullptr;
    }
}

static bool TextIs(const Program* program, const char* text)
{
    return program->textLength == strlen(text) && memcmp(program->text, text, strlen(text)) == 0;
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
        CHECK(moved->data.pointer.position.x == 100.0f && moved->data.pointer.position.y == 120.0f,
              "the pointer moves in the window's units");
        CHECK(Find(program, mwin_eventCursorEntered, 0) != nullptr, "the pointer enters");
        program->defaultGlyph = Glyph(program);
        for (int i = 0; i < 2; i++)
        {
            Fake(program, XCB_BUTTON_PRESS, 1, 0, 0);
            Fake(program, XCB_BUTTON_RELEASE, 1, 0, 0);
        }
        break;
    }
    case phaseClicks:
        CHECK(Find(program, mwin_eventButtonDown, 0)->data.pointer.clickCount == 1 &&
                  Find(program, mwin_eventButtonDown, 1)->data.pointer.clickCount == 2 &&
                  Find(program, mwin_eventButtonDown, 0)->data.pointer.button ==
                      mwin_mouseButtonLeft,
              "a quick second click is a double click");
        CHECK(Find(program, mwin_eventButtonDown, 0)->data.pointer.buttons == 1 &&
                  Find(program, mwin_eventButtonUp, 0)->data.pointer.buttons == 0,
              "the left button held while down");
        Fake(program, XCB_BUTTON_PRESS, 4, 0, 0);
        Fake(program, XCB_BUTTON_RELEASE, 4, 0, 0);
        break;
    case phaseWheel:
        CHECK(Find(program, mwin_eventWheel, 0)->data.wheel.y == 1.0f &&
                  Find(program, mwin_eventButtonDown, 0) == nullptr,
              "button 4 turns the wheel away from the user");
        for (uint8_t button = 6; button <= 7; button++)
        {
            Fake(program, XCB_BUTTON_PRESS, button, 0, 0);
            Fake(program, XCB_BUTTON_RELEASE, button, 0, 0);
        }
        break;
    case phaseSideWheel:
    {
        const mwinWheelEvent* left = &Find(program, mwin_eventWheel, 0)->data.wheel;
        const mwinWheelEvent* right = &Find(program, mwin_eventWheel, 1)->data.wheel;
        CHECK(left->x == -1.0f && left->y == 0.0f && right->x == 1.0f && right->y == 0.0f,
              "buttons 6 and 7 turn it left and right");
        // Button 0, which no device has but another program can send.
        Send(program, context, 0);
        // The X server's pointer has ten buttons: the tenth is no one's.
        for (uint8_t button = 10; button >= 8; button -= 2)
        {
            Fake(program, XCB_BUTTON_PRESS, button, 0, 0);
            Fake(program, XCB_BUTTON_RELEASE, button, 0, 0);
        }
        break;
    }
    case phaseBack:
        CHECK(Find(program, mwin_eventButtonDown, 0)->data.pointer.button == mwin_mouseButtonBack &&
                  Find(program, mwin_eventButtonDown, 0)->data.pointer.buttons ==
                      1u << (mwin_mouseButtonBack - 1) &&
                  Find(program, mwin_eventButtonDown, 1) == nullptr,
              "button 8 the back button, and button 0 and the tenth left out");
        CHECK(mwinWindow_RequestCursorShape(context, program->window, mwin_shapeText, nullptr) ==
                  mwin_success,
              "a text cursor");
        break;
    case phaseShape:
    {
        CHECK(outcome == mwin_outcomeDone && ShowsOtherSoon(program),
              "the shape from the theme or the cursor font");
        mwinIconImage images[2];
        mwinCursorDef def = CursorImagesDef(images);
        CHECK(mwinCreateCursor(context, &def, &program->cursor) == mwin_success &&
                  mwinWindow_RequestCursorImage(context, program->window, program->cursor,
                                                nullptr) == mwin_success,
              "a cursor made from images");
        break;
    }
    case phaseImage:
        CHECK(outcome == mwin_outcomeDone && ShowsRedSoon(program, true),
              "the image for scale 1, with its hotspot");
        CHECK(mwinWindow_RequestCursorShape(context, program->window, mwin_shapeText, nullptr) ==
                  mwin_success,
              "a shape again");
        break;
    case phaseShapeAgain:
        CHECK(outcome == mwin_outcomeDone && ShowsRedSoon(program, false),
              "the shape in the image's place");
        CHECK(mwinWindow_RequestCursorImage(context, program->window, program->cursor, nullptr) ==
                  mwin_success,
              "the image again");
        break;
    case phaseImageAgain:
        CHECK(outcome == mwin_outcomeDone && ShowsRedSoon(program, true),
              "the image in the shape's place");
        CHECK(mwinDestroyCursor(context, program->cursor) == mwin_success, "destroyed");
        break;
    case phaseDestroyed:
        CHECK(ShowsRedSoon(program, false), "destroyed, the window shows the default shape");
        CHECK(mwinWindow_RequestCursorMode(context, program->window, mwin_cursorConfinedHidden,
                                           nullptr) == mwin_success,
              "confine and hide");
        break;
    case phaseConfine:
        CHECK(outcome == mwin_outcomeDone && !CanGrab(program),
              "confined: the window holds a grab");
        CHECK(mwinWindow_RequestCursorMode(context, program->window, mwin_cursorVisible, nullptr) ==
                  mwin_success,
              "release");
        break;
    case phaseRelease:
        CHECK(outcome == mwin_outcomeDone && CanGrabSoon(program), "released: the grab goes");
        // Requests sent after the confinement's have been taken.
        CHECK(PointerAtSoon(program, 100, 120), "confined, the pointer stayed where it was");
        CHECK(mwinWindow_RequestCursorMode(context, program->window, mwin_cursorCaptured,
                                           nullptr) == mwin_success,
              "capture");
        break;
    case phaseCapture:
        CHECK(outcome == mwin_outcomeDone && !CanGrab(program), "captured: grabbed and hidden");
        CHECK(PointerAtSoon(program, 320, 240), "captured, the pointer kept in the middle");
        CHECK(RawMotionSelected(program, context), "captured: raw motion selected on the root");
        // Relative motion, as a mouse makes it.
        Fake(program, XCB_MOTION_NOTIFY, 1, 5, -3);
        break;
    case phaseRaw:
    {
        const mwinEvent* delta = Find(program, mwin_eventRawPointerDelta, 0);
        CHECK(delta->data.delta.x == 5.0f && delta->data.delta.y == -3.0f,
              "raw motion while captured");
        CHECK(mwinWindow_RequestCursorMode(context, program->window, mwin_cursorVisible, nullptr) ==
                  mwin_success,
              "release the capture");
        break;
    }
    case phaseUncapture:
        CHECK(outcome == mwin_outcomeDone && CanGrabSoon(program), "released: the grab goes");
        CHECK(!RawMotionSelected(program, context), "released: raw motion no longer selected");
        break;
    default:
        break;
    }
}

// Checks what the phase brought, and starts the next.
static void Advance(Program* program, mwinContext* context)
{
    const mwinEvent* down = Find(program, mwin_eventKeyDown, 0);
    switch (program->phase)
    {
    case phaseCreate:
        CHECK(mwinWindow_RequestFocus(context, program->window, nullptr) == mwin_success, "focus");
        break;
    case phaseFocus:
        CHECK(!RawMotionSelected(program, context),
              "no raw motion selected while no window holds the cursor captured");
        Fake(program, XCB_KEY_PRESS, KEYCODE_A, 0, 0);
        Fake(program, XCB_KEY_RELEASE, KEYCODE_A, 0, 0);
        break;
    case phaseKeys:
        CHECK(down != nullptr && down->data.key.code == mwin_codeKeyA &&
                  down->data.key.key == 'a' && !down->data.key.repeat && TextIs(program, "a"),
              "a key, what it means, and its text");
        Fake(program, XCB_KEY_PRESS, KEYCODE_SHIFT_L, 0, 0);
        Fake(program, XCB_KEY_PRESS, KEYCODE_A, 0, 0);
        Fake(program, XCB_KEY_RELEASE, KEYCODE_A, 0, 0);
        Fake(program, XCB_KEY_RELEASE, KEYCODE_SHIFT_L, 0, 0);
        break;
    case phaseShift:
    {
        const mwinEvent* a = Find(program, mwin_eventKeyDown, 1);
        CHECK(a != nullptr && a->data.key.key == 'a' &&
                  (a->data.key.modifiers & mwin_modShift) != 0 && TextIs(program, "A"),
              "Shift changes the text, not the meaning");
        // The test's compose file: backslash and x, 100 bytes.
        Tap(program, KEYCODE_BACKSLASH);
        Tap(program, KEYCODE_X);
        break;
    }
    case phaseComposeFit:
        CHECK(TextIs(program, FIT_TEXT) && Find(program, mwin_eventInputStateReset, 0) == nullptr,
              "a composed text of 100 bytes types whole");
        // Backslash and q, 200 bytes, past the room.
        Tap(program, KEYCODE_BACKSLASH);
        Tap(program, KEYCODE_Q);
        break;
    case phaseComposePast:
    {
        const mwinEvent* q = Find(program, mwin_eventKeyDown, 1);
        const mwinEvent* reset = Find(program, mwin_eventInputStateReset, 0);
        CHECK(program->textLength == 0 && q != nullptr && reset > q,
              "a composed text past the window's text room is lost with a reset after its key");
        Fake(program, XCB_KEY_PRESS, KEYCODE_A, 0, 0);
        break;
    }
    case phaseRepeat:
        CHECK(Find(program, mwin_eventKeyUp, 0) == nullptr && program->textLength >= 3,
              "the X server's repeats, without releases, each typing");
        Fake(program, XCB_KEY_RELEASE, KEYCODE_A, 0, 0);
        Fake(program, XCB_MOTION_NOTIFY, 0, 100, 120);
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
    def.size = (mwinSize){640.0f, 480.0f};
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
        (void)printf("timed out in phase %d\n", (int)program->phase);
        program->timedOut = true;
        return mwin_frameStop;
    }
    else
    {
        struct timespec pause = {0, 1000000};
        // hygiene: yields between frames; the wait ends on a report, within the deadline
        (void)nanosleep(&pause, nullptr);
    }
    return program->phase == phaseDone ? mwin_frameStop : mwin_frameContinue;
}

int main(void)
{
    DisplayRequired();
    unsetenv("WAYLAND_DISPLAY");
    Program program = {.beganNs = NowNs(), .timesWithin = true};
    program.connection = DisplayConnect();
    program.root = xcb_setup_roots_iterator(xcb_get_setup(program.connection)).data->root;
    // XFixes answers only a client that told its version.
    free(xcb_xfixes_query_version_reply(
        program.connection, xcb_xfixes_query_version(program.connection, 4, 0), nullptr));
    // Nothing holds the pointer before the test.
    Fake(&program, XCB_MOTION_NOTIFY, 0, 1000, 700);
    // Two compose sequences of the test's, the only ones.
    setenv("LANG", "en_US.UTF-8", 1);
    char compose[] = "/tmp/mwin-compose-XXXXXX";
    int file = mkstemp(compose);
    static const char sequences[] = "<backslash> <x> : \"" FIT_TEXT "\"\n"
                                    "<backslash> <q> : \"" PAST_TEXT "\"\n";
    bool written = file >= 0 && write(file, sequences, sizeof(sequences) - 1) ==
                                    (ssize_t)(sizeof(sequences) - 1);
    if (file >= 0)
    {
        (void)close(file);
    }
    CHECK(written, "the compose file is written");
    setenv("XCOMPOSEFILE", compose, 1);
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    def.context.limits.textBytesPerWindow = TEXT_ROOM;
    CHECK(mwinRun(&def) == mwin_success, "the program runs on the X server");
    CHECK(!program.timedOut, "every phase completes in time");
    CHECK(program.phase == phaseDone, "every phase ran");
    CHECK(program.timesWithin,
          "every input record is timed between the test's start and its reading");
    (void)unlink(compose);
    xcb_disconnect(program.connection);
    return s_failures == 0 ? 0 : 1;
}
