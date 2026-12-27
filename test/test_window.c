// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The window contract against the test backend: creation and its
// notifications, requests paired with exactly one completion after the
// notifications they caused, superseding, the answers a platform may
// give, close and destroy (a window's own critical records, waiting
// notifications and requests going, another's staying), the critical
// ring full and a critical frame that stops, stale ids, the named
// limits and their bounds exactly, one ordered
// stream across windows, coalescing, timestamps, refusals, and every
// byte of memory returned. Each test is a program: its frame function
// runs one step per frame, and the test backend pumps between frames.

#include "test_program.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static void CreationStep(Program* program, mwinContext* context, int step)
{
    mwinWindowState state;
    if (step == 0)
    {
        CHECK(mwinContext_SetTestScale(context, 1.5f) == mwin_success, "scale");
        program->windows[0] = Create(context, &program->requests[0]);
        CHECK(program->windows[0].index1 != 0, "the id is live at once");
        CHECK(mwinWindow_GetState(context, program->windows[0], &state) == mwin_success &&
                  !state.created,
              "not created before the platform answers");
        return;
    }
    Drain(program, context);
    static const mwinEventKind expected[] = {
        mwin_eventWindowCreated,    mwin_eventScaleChanged, mwin_eventResized,
        mwin_eventPixelSizeChanged, mwin_eventModeChanged,  mwin_eventShown,
        mwin_eventRequestCompleted,
    };
    CHECK(Types(program, expected, 7), "creation reports, then its completion");
    const mwinCompletion* completion = &program->events[6].data.completion;
    CHECK(SameId(completion->request, program->requests[0]) &&
              completion->kind == mwin_requestCreate && completion->outcome == mwin_outcomeDone,
          "the completion names the creation request");
    CHECK(SameWindow(program->events[0].window, program->windows[0]), "records name the window");
    CHECK(mwinWindow_GetState(context, program->windows[0], &state) == mwin_success &&
              state.created && state.visible && state.scale == 1.5f && state.size.width == 640.0f &&
              state.pixelSize.width == 960 && state.pixelSize.height == 720,
          "the state follows the notifications");
    program->done = true;
}

static void TestCreation(void)
{
    Program program = {.step = CreationStep};
    CHECK(Run(&program) == mwin_success, "the program runs");
    CHECK(program.quitCalls == 1 && program.quitStatus == mwin_success, "quit once");
}

static void RequestStep(Program* program, mwinContext* context, int step)
{
    mwinWindowId window = program->windows[0];
    if (step == 0)
    {
        program->windows[0] = Create(context, nullptr);
        return;
    }
    Drain(program, context);
    if (step == 1)
    {
        CHECK(mwinWindow_RequestSize(context, window, (mwinSize){800.0f, 600.0f},
                                     &program->requests[0]) == mwin_success,
              "a size request");
        CHECK(mwinWindow_RequestTitle(context, window, "Neu", 3, &program->requests[1]) ==
                  mwin_success,
              "a title request");
        return;
    }
    static const mwinEventKind expected[] = {mwin_eventResized, mwin_eventPixelSizeChanged,
                                             mwin_eventRequestCompleted,
                                             mwin_eventRequestCompleted};
    CHECK(Types(program, expected, 4), "notifications, then completions in order");
    CHECK(SameId(program->events[2].data.completion.request, program->requests[0]) &&
              SameId(program->events[3].data.completion.request, program->requests[1]),
          "each request answered once");
    CHECK(program->events[0].data.size.width == 800.0f, "the new size");
    char title[8];
    size_t length = 0;
    CHECK(mwinWindow_GetTestTitle(context, window, title, sizeof(title), &length) == mwin_success &&
              length == 3 && memcmp(title, "Neu", 3) == 0,
          "the platform shows the new title");
    CHECK(mwinWindow_GetTestTitle(context, window, nullptr, 0, &length) == mwin_errorCapacity &&
              length == 3,
          "its length without a buffer");
    program->done = true;
}

static void TestRequests(void)
{
    Program program = {.step = RequestStep};
    CHECK(Run(&program) == mwin_success, "the program runs");
}

static void SupersedeStep(Program* program, mwinContext* context, int step)
{
    mwinWindowId window = program->windows[0];
    if (step == 0)
    {
        program->windows[0] = Create(context, nullptr);
        return;
    }
    Drain(program, context);
    if (step == 1)
    {
        bool held = false;
        CHECK(mwinContext_EnableTestHold(context, true) == mwin_success &&
                  mwinContext_IsTestHoldEnabled(context, &held) == mwin_success && held,
              "hold, read back");
        CHECK(mwinWindow_RequestSize(context, window, (mwinSize){100.0f, 100.0f},
                                     &program->requests[0]) == mwin_success &&
                  mwinWindow_RequestSize(context, window, (mwinSize){200.0f, 100.0f},
                                         &program->requests[1]) == mwin_success,
              "two size requests");
        return;
    }
    if (step == 2)
    {
        CHECK(program->eventCount == 1 &&
                  program->events[0].data.completion.outcome == mwin_outcomeSuperseded &&
                  SameId(program->events[0].data.completion.request, program->requests[0]),
              "the first is superseded at once");
        bool held = true;
        CHECK(mwinContext_EnableTestHold(context, false) == mwin_success &&
                  mwinContext_IsTestHoldEnabled(context, &held) == mwin_success && !held &&
                  mwinContext_IsTestHoldEnabled(context, nullptr) == mwin_errorInvalid,
              "release, read back");
        return;
    }
    static const mwinEventKind expected[] = {mwin_eventResized, mwin_eventPixelSizeChanged,
                                             mwin_eventRequestCompleted};
    CHECK(Types(program, expected, 3) && program->events[0].data.size.width == 200.0f &&
              SameId(program->events[2].data.completion.request, program->requests[1]),
          "the second is carried out");
    program->done = true;
}

static void TestSuperseding(void)
{
    Program program = {.step = SupersedeStep};
    CHECK(Run(&program) == mwin_success, "the program runs");
}

static void AnswerStep(Program* program, mwinContext* context, int step)
{
    mwinWindowId window = program->windows[0];
    if (step == 0)
    {
        program->windows[0] = Create(context, nullptr);
        CHECK(mwinContext_SetTestAnswer(context, mwin_requestPosition, mwin_outcomeUnsupported) ==
                      mwin_success &&
                  mwinContext_SetTestAnswer(context, mwin_requestFocus, mwin_outcomeDenied) ==
                      mwin_success,
              "answers");
        CHECK(mwinContext_SetTestAnswer(context, mwin_requestFocus, mwin_outcomeSuperseded) ==
                  mwin_errorInvalid,
              "only the core supersedes");
        return;
    }
    Drain(program, context);
    if (step == 1)
    {
        CHECK(mwinWindow_RequestPosition(context, window, (mwinPosition){10.0f, 20.0f}, nullptr) ==
                      mwin_success &&
                  mwinWindow_RequestFocus(context, window, nullptr) == mwin_success,
              "requests the platform refuses");
        return;
    }
    CHECK(program->eventCount == 2 &&
              program->events[0].data.completion.outcome == mwin_outcomeUnsupported &&
              program->events[1].data.completion.outcome == mwin_outcomeDenied,
          "refusals are completions, with nothing moved");
    program->done = true;
}

static void TestAnswers(void)
{
    Program program = {.step = AnswerStep};
    CHECK(Run(&program) == mwin_success, "the program runs");
}

static void CloseStep(Program* program, mwinContext* context, int step)
{
    mwinWindowId window = program->windows[0];
    if (step == 0)
    {
        program->windows[0] = Create(context, nullptr);
        return;
    }
    Drain(program, context);
    if (step == 1)
    {
        mwinEvent close = {.kind = mwin_eventCloseRequested, .window = window};
        CHECK(mwinContext_PostTestEvent(context, &close) == mwin_success, "the close button");
        return;
    }
    if (step == 2)
    {
        mwinWindowState state;
        CHECK(program->eventCount == 1 && program->events[0].kind == mwin_eventCloseRequested &&
                  mwinWindow_GetState(context, window, &state) == mwin_success,
              "a close request closes nothing");
        CHECK(mwinContext_EnableTestHold(context, true) == mwin_success, "hold");
        CHECK(mwinWindow_RequestMode(context, window, mwin_modeMaximized, &program->requests[0]) ==
                  mwin_success,
              "a request in flight");
        CHECK(mwinDestroyWindow(context, window) == mwin_success, "destroy");
        CHECK(mwinDestroyWindow(context, window) == mwin_errorStale, "destroy once");
        mwinWindowState state2;
        CHECK(mwinWindow_GetState(context, window, &state2) == mwin_errorStale &&
                  mwinWindow_RequestFocus(context, window, nullptr) == mwin_errorStale &&
                  mwinWindow_RequestSize(context, window, (mwinSize){1.0f, 1.0f}, nullptr) ==
                      mwin_errorStale &&
                  mwinWindow_RequestTitle(context, window, "x", 1, nullptr) == mwin_errorStale,
              "a stale id is refused");
        Drain(program, context);
        static const mwinEventKind expected[] = {mwin_eventRequestCompleted,
                                                 mwin_eventWindowDestroyed};
        CHECK(Types(program, expected, 2) &&
                  program->events[0].data.completion.outcome == mwin_outcomeCancelled,
              "its request is cancelled, then it is destroyed");
        CHECK(mwinContext_EnableTestHold(context, false) == mwin_success, "release");
        return;
    }
    CHECK(program->eventCount == 0, "nothing answers a destroyed window's requests");
    program->done = true;
}

static void TestCloseAndDestroy(void)
{
    Program program = {.step = CloseStep};
    CHECK(Run(&program) == mwin_success, "the program runs");
}

// Destroying a window takes its records out of the critical ring and
// leaves another window's there.
static void CriticalStep(Program* program, mwinContext* context, int step)
{
    if (step == 0)
    {
        program->windows[0] = Create(context, nullptr);
        program->windows[1] = Create(context, nullptr);
        return;
    }
    if (step == 1)
    {
        Drain(program, context);
        mwinEvent lost = {.kind = mwin_eventSurfaceLost, .window = program->windows[0]};
        mwinEvent other = {.kind = mwin_eventSurfaceLost, .window = program->windows[1]};
        CHECK(mwinContext_PostTestEvent(context, &lost) == mwin_success &&
                  mwinContext_PostTestEvent(context, &other) == mwin_success,
              "both windows lose their surfaces");
        return;
    }
    if (step == 2)
    {
        return; // the critical frame after the first record leaves it waiting
    }
    // In the critical frame after the second record both wait; the first
    // window goes before they are read.
    CHECK(mwinDestroyWindow(context, program->windows[0]) == mwin_success, "destroy the first");
    Drain(program, context);
    int first = 0;
    int second = 0;
    int destroyed = 0;
    for (int i = 0; i < program->eventCount; i++)
    {
        const mwinEvent* event = &program->events[i];
        first +=
            event->kind == mwin_eventSurfaceLost && SameWindow(event->window, program->windows[0]);
        second +=
            event->kind == mwin_eventSurfaceLost && SameWindow(event->window, program->windows[1]);
        destroyed += event->kind == mwin_eventWindowDestroyed;
    }
    CHECK(first == 0 && second == 1 && destroyed == 1,
          "the destroyed window's record goes, the other's stays");
    program->done = true;
}

static void TestDestroyedCritical(void)
{
    Program program = {.step = CriticalStep};
    CHECK(Run(&program) == mwin_success, "the program runs");
}

// Destroying a window drops its waiting notifications but keeps the
// completions, the cancelled one included.
static void DropStep(Program* program, mwinContext* context, int step)
{
    mwinWindowId window = program->windows[0];
    if (step == 0)
    {
        program->windows[0] = Create(context, nullptr);
        return;
    }
    if (step == 1)
    {
        Drain(program, context);
        mwinEvent resized = {.kind = mwin_eventResized, .window = window};
        resized.data.size = (mwinSize){30.0f, 30.0f};
        CHECK(mwinContext_PostTestEvent(context, &resized) == mwin_success &&
                  mwinContext_EnableTestHold(context, true) == mwin_success &&
                  mwinWindow_RequestMode(context, window, mwin_modeMaximized,
                                         &program->requests[0]) == mwin_success,
              "a size waits, a request in flight");
        return;
    }
    CHECK(mwinDestroyWindow(context, window) == mwin_success, "destroy with the size waiting");
    Drain(program, context);
    static const mwinEventKind expected[] = {mwin_eventRequestCompleted, mwin_eventWindowDestroyed};
    CHECK(Types(program, expected, 2) &&
              program->events[0].data.completion.outcome == mwin_outcomeCancelled,
          "the size goes, the cancelled request stays");
    CHECK(mwinContext_EnableTestHold(context, false) == mwin_success, "release");
    program->done = true;
}

static void TestDestroyDropsNotifications(void)
{
    Program program = {.step = DropStep};
    CHECK(Run(&program) == mwin_success, "the program runs");
}

// Requests at the edges: an empty title with no bytes, a title of the
// most bytes that is not UTF-8, visibility, a window made maximized,
// and every request slot of a window used twice over.
static void EdgeStep(Program* program, mwinContext* context, int step)
{
    mwinWindowId window = program->windows[0];
    mwinWindowState state;
    if (step == 0)
    {
        program->windows[0] = Create(context, nullptr);
        mwinWindowDef def = mwinDefaultWindowDef();
        def.size = (mwinSize){640.0f, 480.0f};
        def.mode = mwin_modeMaximized;
        CHECK(mwinCreateWindow(context, &def, &program->windows[1], nullptr) == mwin_success,
              "a window made maximized");
        return;
    }
    Drain(program, context);
    if (step == 1)
    {
        static char title[1024];
        memset(title, 'a', sizeof(title));
        title[0] = (char)0xFF;
        CHECK(mwinWindow_RequestTitle(context, window, title, sizeof(title), nullptr) ==
                  mwin_errorInvalid,
              "a title of the most bytes, not UTF-8, is misuse");
        CHECK(mwinWindow_RequestTitle(context, window, nullptr, 0, nullptr) == mwin_success &&
                  mwinWindow_RequestVisible(context, window, false, nullptr) == mwin_success,
              "an empty title, and hiding");
        return;
    }
    if (step == 2)
    {
        int completions = 0;
        for (int i = 0; i < program->eventCount; i++)
        {
            completions += program->events[i].kind == mwin_eventRequestCompleted &&
                           program->events[i].data.completion.outcome == mwin_outcomeDone;
        }
        CHECK(completions == 2 && mwinWindow_GetState(context, window, &state) == mwin_success &&
                  !state.visible,
              "both carried out");
    }
    // Twice, every request slot: each is free again once its completion
    // is read.
    if (step == 2 || step == 3)
    {
        bool all = true;
        for (int i = 0; i < 32; i++)
        {
            all = all &&
                  mwinWindow_RequestSize(context, window, (mwinSize){100.0f + (float)i, 100.0f},
                                         nullptr) == mwin_success;
        }
        CHECK(all, "32 requests");
        return;
    }
    program->done = true;
}

static void TestRequestEdges(void)
{
    Program program = {.step = EdgeStep};
    CHECK(Run(&program) == mwin_success, "the program runs");
}

// Destroying a window cancels its own requests only.
static void NeighbourStep(Program* program, mwinContext* context, int step)
{
    if (step == 0)
    {
        program->windows[0] = Create(context, nullptr);
        program->windows[1] = Create(context, nullptr);
        return;
    }
    Drain(program, context);
    if (step == 1)
    {
        CHECK(mwinContext_EnableTestHold(context, true) == mwin_success &&
                  mwinWindow_RequestSize(context, program->windows[0], (mwinSize){10.0f, 10.0f},
                                         nullptr) == mwin_success &&
                  mwinWindow_RequestSize(context, program->windows[1], (mwinSize){20.0f, 20.0f},
                                         &program->requests[0]) == mwin_success &&
                  mwinDestroyWindow(context, program->windows[0]) == mwin_success &&
                  mwinContext_EnableTestHold(context, false) == mwin_success,
              "a request each, then the first window goes");
        return;
    }
    bool done = false;
    for (int i = 0; i < program->eventCount; i++)
    {
        const mwinEvent* event = &program->events[i];
        done = done || (event->kind == mwin_eventRequestCompleted &&
                        SameId(event->data.completion.request, program->requests[0]) &&
                        event->data.completion.outcome == mwin_outcomeDone);
    }
    CHECK(done, "the other window's request is carried out");
    program->done = true;
}

static void TestDestroyLeavesNeighbours(void)
{
    Program program = {.step = NeighbourStep};
    CHECK(Run(&program) == mwin_success, "the program runs");
}

// The critical ring holds a lost surface of every window and a lifecycle
// record at once.
static void FullCriticalStep(Program* program, mwinContext* context, int step)
{
    if (step == 0)
    {
        program->windows[0] = Create(context, nullptr);
        program->windows[1] = Create(context, nullptr);
        return;
    }
    if (step == 1)
    {
        Drain(program, context);
        mwinEvent first = {.kind = mwin_eventSurfaceLost, .window = program->windows[0]};
        mwinEvent second = {.kind = mwin_eventSurfaceLost, .window = program->windows[1]};
        mwinEvent suspending = {.kind = mwin_eventSuspending};
        CHECK(mwinContext_PostTestEvent(context, &first) == mwin_success &&
                  mwinContext_PostTestEvent(context, &second) == mwin_success &&
                  mwinContext_PostTestEvent(context, &suspending) == mwin_success,
              "both surfaces lost, then the program suspended");
        return;
    }
    if (step < 5)
    {
        return; // the critical frames leave the records waiting
    }
    Drain(program, context);
    // Suspending resets each window's input after them.
    static const mwinEventKind expected[] = {mwin_eventSurfaceLost, mwin_eventSurfaceLost,
                                             mwin_eventSuspending, mwin_eventInputStateReset,
                                             mwin_eventInputStateReset};
    CHECK(Types(program, expected, 5), "all three wait in the critical ring");
    program->done = true;
}

static void TestFullCriticalRing(void)
{
    Program program = {.step = FullCriticalStep};
    mwinContextDef def = mwinDefaultContextDef();
    def.limits.windows = 2;
    CHECK(RunWith(&program, def) == mwin_success, "the program runs");
}

// A critical frame that stops the program is its last frame.
static void StopStep(Program* program, mwinContext* context, int step)
{
    CHECK(!program->done, "no frame after the one that stopped");
    if (step == 0)
    {
        program->windows[0] = Create(context, nullptr);
        return;
    }
    if (step == 1)
    {
        mwinEvent lost = {.kind = mwin_eventSurfaceLost, .window = program->windows[0]};
        CHECK(mwinContext_PostTestEvent(context, &lost) == mwin_success, "the surface goes");
        return;
    }
    program->done = true; // in the critical frame of the lost surface
}

static void TestStopInCriticalFrame(void)
{
    Program program = {.step = StopStep};
    CHECK(Run(&program) == mwin_success && program.frame == 3, "the program runs three frames");
}

static void LimitStep(Program* program, mwinContext* context, int step)
{
    mwinWindowDef def = mwinDefaultWindowDef();
    mwinWindowId extra = {0};
    if (step == 0)
    {
        for (int i = 0; i < 8; i++)
        {
            CHECK(mwinCreateWindow(context, &def, &program->windows[i], nullptr) == mwin_success,
                  "eight windows");
        }
        CHECK(mwinCreateWindow(context, &def, &extra, nullptr) == mwin_errorCapacity, "not nine");
        CHECK(mwinDestroyWindow(context, program->windows[0]) == mwin_success, "destroy one");
        CHECK(mwinCreateWindow(context, &def, &extra, nullptr) == mwin_errorCapacity,
              "its slot waits for its destroyed record");
        return;
    }
    Drain(program, context);
    if (step == 1)
    {
        CHECK(mwinCreateWindow(context, &def, &program->windows[0], nullptr) == mwin_success,
              "the slot is free once drained");
        mwinWindowId window = program->windows[1];
        CHECK(mwinContext_EnableTestHold(context, true) == mwin_success, "hold");
        for (int i = 0; i < 32; i++)
        {
            CHECK(mwinWindow_RequestSize(context, window, (mwinSize){10.0f + (float)i, 10.0f},
                                         nullptr) == mwin_success,
                  "32 requests");
        }
        CHECK(mwinWindow_RequestSize(context, window, (mwinSize){5.0f, 5.0f}, nullptr) ==
                  mwin_errorCapacity,
              "33 are too many while the completions wait");
        return;
    }
    CHECK(mwinWindow_RequestSize(context, program->windows[1], (mwinSize){5.0f, 5.0f}, nullptr) ==
              mwin_success,
          "draining frees them");
    program->done = true;
}

static void TestLimits(void)
{
    Program program = {.step = LimitStep};
    CHECK(Run(&program) == mwin_success, "the program runs");
}

static void OrderStep(Program* program, mwinContext* context, int step)
{
    mwinWindowId a = program->windows[0];
    mwinWindowId b = program->windows[1];
    if (step == 0)
    {
        program->windows[0] = Create(context, nullptr);
        program->windows[1] = Create(context, nullptr);
        return;
    }
    Drain(program, context);
    if (step == 1)
    {
        mwinEvent event = {.kind = mwin_eventFocusLost, .window = a};
        CHECK(mwinContext_SetTestTime(context, 1000) == mwin_success, "time");
        CHECK(mwinContext_PostTestEvent(context, &event) == mwin_success, "focus leaves A");
        event = (mwinEvent){.kind = mwin_eventFocusGained, .window = b};
        CHECK(mwinContext_PostTestEvent(context, &event) == mwin_success, "and enters B");
        for (int i = 1; i <= 3; i++)
        {
            event = (mwinEvent){.kind = mwin_eventResized, .window = a};
            event.data.size = (mwinSize){(float)(100 * i), 50.0f};
            CHECK(mwinContext_PostTestEvent(context, &event) == mwin_success,
                  "the user drags A's edge");
        }
        CHECK(mwinContext_SetTestTime(context, 999) == mwin_errorInvalid, "time goes forward");
        return;
    }
    static const mwinEventKind expected[] = {mwin_eventFocusLost, mwin_eventInputStateReset,
                                             mwin_eventFocusGained, mwin_eventResized};
    CHECK(Types(program, expected, 4) && SameWindow(program->events[0].window, a) &&
              SameWindow(program->events[1].window, a) && SameWindow(program->events[2].window, b),
          "one stream in arrival order across windows, a reset after focus leaves");
    CHECK(program->events[3].data.size.width == 300.0f, "resizes coalesce to the newest");
    CHECK(program->events[0].timeNs == 1000, "records carry the platform's time");
    program->done = true;
}

static void TestOrderAndCoalescing(void)
{
    Program program = {.step = OrderStep};
    CHECK(Run(&program) == mwin_success, "the program runs");
}

static void RefusalStep(Program* program, mwinContext* context, int step)
{
    (void)step;
    CHECK(mwinContext_GetMisuse(context) == 0 && mwinContext_GetMisuse(nullptr) == 0,
          "no misuse yet");
    mwinWindowDef def = mwinDefaultWindowDef();
    mwinWindowId window = {0};
    def.cookie = 0;
    CHECK(mwinCreateWindow(context, &def, &window, nullptr) == mwin_errorInvalid, "cookie");
    def = mwinDefaultWindowDef();
    def.size.width = NAN;
    CHECK(mwinCreateWindow(context, &def, &window, nullptr) == mwin_errorInvalid, "size");
    def = mwinDefaultWindowDef();
    def.background = 0x20406080u;
    CHECK(mwinCreateWindow(context, &def, &window, nullptr) == mwin_errorInvalid,
          "a background one could see through");
    def = mwinDefaultWindowDef();
    def.title = "\xC0\xAF";
    def.titleLength = 2;
    CHECK(mwinCreateWindow(context, &def, &window, nullptr) == mwin_errorInvalid,
          "an overlong title is not UTF-8");
    def = mwinDefaultWindowDef();
    def.canvasLength = 1;
    CHECK(mwinCreateWindow(context, &def, &window, nullptr) == mwin_errorInvalid,
          "a canvas selector with no text");
    static char longSelector[MWIN_MAX_CANVAS_SELECTOR_BYTES + 1];
    memset(longSelector, 'a', sizeof(longSelector));
    def.canvas = longSelector;
    def.canvasLength = sizeof(longSelector);
    CHECK(mwinCreateWindow(context, &def, &window, nullptr) == mwin_errorLimit,
          "a canvas selector past its named bound");
    static char longTitle[1025];
    memset(longTitle, 'a', sizeof(longTitle));
    def = mwinDefaultWindowDef();
    def.title = longTitle;
    def.titleLength = sizeof(longTitle);
    CHECK(mwinCreateWindow(context, &def, &window, nullptr) == mwin_errorCapacity,
          "a def's title past the titleBytes limit");
    window = Create(context, nullptr);
    CHECK(mwinWindow_RequestTitle(context, window, longTitle, sizeof(longTitle), nullptr) ==
              mwin_errorCapacity,
          "a title past the limit");
    CHECK(mwinWindow_RequestTitle(context, window, "\xFF", 1, nullptr) == mwin_errorInvalid,
          "a title that is not UTF-8");
    CHECK(mwinWindow_RequestMode(context, window, 9, nullptr) == mwin_errorInvalid, "a mode");
    CHECK(mwinWindow_RequestPosition(context, window, (mwinPosition){INFINITY, 0.0f}, nullptr) ==
              mwin_errorInvalid,
          "a position");
    CHECK(mwinWindow_RequestSize(context, window, (mwinSize){-1.0f, 1.0f}, nullptr) ==
              mwin_errorInvalid,
          "a negative size");
    mwinEvent event = {.kind = mwin_eventRequestCompleted, .window = window};
    CHECK(mwinContext_PostTestEvent(context, &event) == mwin_errorInvalid,
          "completions are the core's");
    CHECK(mwinContext_NextEvent(nullptr, &event) == mwin_errorInvalid, "a NULL context");
    CHECK(mwinWindow_GetState(context, window, nullptr) == mwin_errorInvalid,
          "a getter's missing output");
    mwinWindowId never = {3, 7};
    CHECK(mwinDestroyWindow(context, never) == mwin_errorStale, "an id never given");
    // Each invalid refusal of the live context counts; the capacity
    // refusal, the NULL context and the stale id do not.
    CHECK(mwinContext_GetMisuse(context) == 12, "every misuse counted");
    program->done = true;
}

static void TestRefusals(void)
{
    Program program = {.step = RefusalStep};
    CHECK(Run(&program) == mwin_success, "the program runs");
}

static void NeverStep(Program* program, mwinContext* context, int step)
{
    (void)program;
    (void)context;
    (void)step;
    CHECK(false, "no frame after init fails");
}

typedef struct Counter
{
    size_t live;
    size_t calls;
    size_t failAfter;
} Counter;

static void* CountAlloc(size_t size, size_t alignment, void* context)
{
    Counter* counter = context;
    (void)alignment;
    if (counter->calls++ >= counter->failAfter)
    {
        return nullptr;
    }
    counter->live += size;
    return malloc(size);
}

static void CountFree(void* memory, size_t size, size_t alignment, void* context)
{
    Counter* counter = context;
    (void)alignment;
    counter->live -= size;
    free(memory);
}

static void TestRunAndMemory(void)
{
    Program program = {.step = NeverStep, .initStatus = mwin_errorPlatform};
    CHECK(Run(&program) == mwin_errorPlatform && program.quitCalls == 1 &&
              program.quitStatus == mwin_errorPlatform,
          "a failed init skips the frames and goes to quit");
    Counter counter = {.failAfter = 100};
    mwinContextDef def = mwinDefaultContextDef();
    def.allocator = (mwinAllocator){CountAlloc, CountFree, &counter};
    program = (Program){.step = CreationStep};
    CHECK(RunWith(&program, def) == mwin_success && counter.calls > 0 && counter.live == 0,
          "every byte returned");
    counter = (Counter){.failAfter = 0};
    CHECK(RunWith(&program, def) == mwin_errorCapacity, "no memory, no context");
    // Limits near their most: past size_t on 32-bit targets, where the
    // layout refuses before asking the allocator, and past any allocator
    // elsewhere.
    counter = (Counter){.failAfter = 0};
    def.limits.windows = UINT16_MAX;
    def.limits.notificationsPerWindow = UINT16_MAX;
    def.limits.inputPerWindow = UINT16_MAX;
    def.limits.titleBytes = UINT16_MAX;
    def.limits.textBytesPerWindow = MWIN_MAX_TEXT_BYTES_PER_WINDOW;
    def.limits.localeBytes = UINT16_MAX;
    CHECK(RunWith(&program, def) == mwin_errorCapacity &&
              (sizeof(size_t) > 4 || counter.calls == 0),
          "limits past memory");
    def = mwinDefaultContextDef();
    def.limits.textBytesPerWindow = MWIN_MAX_TEXT_BYTES_PER_WINDOW + 1u;
    counter = (Counter){.failAfter = 100};
    def.allocator = (mwinAllocator){CountAlloc, CountFree, &counter};
    CHECK(RunWith(&program, def) == mwin_errorLimit && counter.calls == 0,
          "a text limit past its named bound, refused before any memory");
    def = mwinDefaultContextDef();
    def.limits.notificationsPerWindow = 20;
    CHECK(RunWith(&program, def) == mwin_errorInvalid, "limits below the bound");
    // The notifications on both bounds exactly: three a monitor, four a
    // gamepad and five of the context's own (85 for the default 16
    // monitors and 8 gamepads), and 15 beyond the requests.
    def.limits.notificationsPerWindow = 84;
    CHECK(RunWith(&program, def) == mwin_errorInvalid, "one below the context's bound");
    def.limits.notificationsPerWindow = 85;
    def.limits.requestsPerWindow = 70;
    program = (Program){.step = CreationStep};
    CHECK(RunWith(&program, def) == mwin_success, "limits on their bounds");
    def.limits.requestsPerWindow = 71;
    CHECK(RunWith(&program, def) == mwin_errorInvalid, "a request past the bound");
    def = mwinDefaultContextDef();
    def.limits.inputPerWindow = 0;
    CHECK(RunWith(&program, def) == mwin_errorInvalid, "no room for input");
    def = mwinDefaultContextDef();
    mwinAppDef app = mwinDefaultAppDef();
    CHECK(app.version == MWIN_ABI_VERSION, "the default carries the headers' version");
    CHECK(mwinRun(&app) == mwin_errorInvalid, "an app without functions");
    // A def built for another release is refused before anything else of
    // it is read, functions or none.
    app.version = MWIN_ABI_VERSION + 1;
    CHECK(mwinRun(&app) == mwin_errorVersion, "a def of a later release");
    app.version = MWIN_ABI_VERSION ^ (1u << 16);
    CHECK(mwinRun(&app) == mwin_errorVersion, "a def of another major");
    app.version = 0;
    CHECK(mwinRun(&app) == mwin_errorVersion, "a def whose version was left zero");
    app.version = MWIN_ABI_VERSION;
    app.init = Init;
    app.frame = Frame;
    app.user = &program;
    // A native backend runs init, which refuses here; without one, or
    // without a window system to reach, the run is refused.
    program = (Program){.step = CreationStep, .initStatus = mwin_errorState};
    mwinResult native = mwinRun(&app);
    CHECK(native == mwin_errorState || native == mwin_errorUnsupported ||
              native == mwin_errorPlatform,
          "the native backend, or none");
}

int main(void)
{
    TestCreation();
    TestRequests();
    TestSuperseding();
    TestAnswers();
    TestCloseAndDestroy();
    TestDestroyedCritical();
    TestDestroyDropsNotifications();
    TestRequestEdges();
    TestDestroyLeavesNeighbours();
    TestFullCriticalRing();
    TestStopInCriticalFrame();
    TestLimits();
    TestOrderAndCoalescing();
    TestRefusals();
    TestRunAndMemory();
    return s_failures == 0 ? 0 : 1;
}
