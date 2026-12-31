// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A Wayland window's states as the compositor configures them, against
// the test compositor of wayland_server.h and its data device:
// - a window made maximized asks the compositor for it, and has focus
//   once configured activated;
// - a largest size with a free height leaves the height free;
// - a configure that changes the height alone resizes the window, and
//   its frame, with no viewporter, has its caption drawn whole at its
//   width and its buttons over the caption's right end;
// - suspended, the window is occluded; neither activated nor suspended,
//   it loses the focus and is revealed;
// - minimized, it stays so through a configure that does not activate
//   it, and is restored by one that does;
// - its frame's minimize button minimizes it, and a configure that was sent
//   before the compositor read that does not bring it back;
// - a maximized mode asked for and configured is done;
// - fullscreen and maximized states together are fullscreen;
// - a maximize still waiting for its configure, superseded by a
//   minimize, is answered once: a clipboard read that takes its slot
//   is answered by its pipe, not by the next configure. Reads of the
//   offered text go first until one finds it, so the client has heard
//   of the offer;
// - configures whose sizes are out of range, a height near the
//   smallest a compositor can say and sides of the largest, change
//   nothing, and a valid one after them resizes the window;
// - a preferred buffer scale of the largest a compositor can say is
//   told as the window's scale, its frame left undrawn rather than
//   overflowing;
// - what is asked in the frame that makes the window: a maximized mode the
//   first configure grants is done by it, or denied by it, minimized is
//   denied, a size is the one the window is made with, a hidden one asked
//   to show is shown, and a shown one asked to hide is made hidden;
// - a mode the compositor sends no configure for is denied in time, or done
//   when the window has it.
// Skipped (exit status 77) without XDG_RUNTIME_DIR or xkb data.

#include "test_harness.h"
#include "wayland_data_server.h"

#include "maul-window/clipboard.h"
#include "maul-window/event.h"

#include <linux/input-event-codes.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define DEADLINE_NS 5000000000ull
#define SETTLE_NS   100000000ull
#define MAX_RECORDS 32
// The caption of the frame the backend draws, which the compositor's
// sizes hold above the content.
#define CAPTION 28

typedef enum Phase
{
    phaseCreate,
    phaseLimits,
    phaseResized,
    phaseOccluded,
    phaseUnfocused,
    phaseMinimized,
    phaseStillMinimized,
    phaseRestored,
    phaseClicked,
    phaseBack,
    phaseAskMaximized,
    phaseMaximized,
    phaseFullscreen,
    phaseSuperseded,
    phaseOffered,
    phaseForgotten,
    phaseHugeScale,
    phaseDone,
} Phase;

typedef struct Program
{
    Server* server;
    DataServer* data;
    Phase phase;
    uint64_t startNs;
    mwinWindowId window;
    mwinRequestId request;
    mwinRequestId minimize;
    mwinRequestId read;
    // A read that tells whether the client heard of the offer, and when
    // the offer was made.
    mwinRequestId probe;
    uint64_t offeredNs;
    mwinEvent records[MAX_RECORDS];
    int count;
    bool timedOut;
} Program;

static uint64_t NowNs(void)
{
    struct timespec now;
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec;
}

// The outcome the program read for a request, or -1.
static int OutcomeOf(const Program* program, mwinRequestId request)
{
    for (int i = 0; i < program->count; i++)
    {
        const mwinEvent* record = &program->records[i];
        if (record->kind == mwin_eventRequestCompleted &&
            record->data.completion.request.index1 == request.index1 &&
            record->data.completion.request.generation == request.generation)
        {
            return (int)record->data.completion.outcome;
        }
    }
    return -1;
}

static int CountCompletions(const Program* program)
{
    int completions = 0;
    for (int i = 0; i < program->count; i++)
    {
        completions += program->records[i].kind == mwin_eventRequestCompleted;
    }
    return completions;
}

static bool Found(const mwinContext* context, mwinRequestId read, const char* expected,
                  size_t length)
{
    char text[16];
    size_t found = 0;
    return mwinRequest_GetClipboardText(context, read, text, sizeof(text), &found) ==
               mwin_success &&
           found == length && memcmp(text, expected, length) == 0;
}

static const mwinEvent* Find(const Program* program, mwinEventKind type)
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

static bool ModeIs(const Program* program, mwinWindowMode mode)
{
    const mwinEvent* changed = Find(program, mwin_eventModeChanged);
    return changed != nullptr && changed->data.mode == mode;
}

static void Configure(const Program* program, int32_t width, int32_t height, const uint32_t* states,
                      int count)
{
    ServerConfigure(program->server, width, height, states, count);
}

static bool Ready(const Program* program)
{
    switch (program->phase)
    {
    case phaseCreate:
        return Find(program, mwin_eventWindowCreated) != nullptr;
    case phaseLimits:
        return ServerShell(program->server).maxSize[0] == 300;
    case phaseResized:
        return Find(program, mwin_eventResized) != nullptr;
    case phaseOccluded:
        return Find(program, mwin_eventOccluded) != nullptr;
    case phaseUnfocused:
        return Find(program, mwin_eventFocusLost) != nullptr &&
               Find(program, mwin_eventRevealed) != nullptr;
    case phaseMinimized:
    case phaseRestored:
    case phaseBack:
    case phaseFullscreen:
        return Find(program, mwin_eventModeChanged) != nullptr;
    case phaseForgotten:
        return OutcomeOf(program, program->read) >= 0 &&
               Find(program, mwin_eventModeChanged) != nullptr;
    case phaseSuperseded:
        return CountCompletions(program) >= 2 && Find(program, mwin_eventModeChanged) != nullptr;
    case phaseClicked:
        // Long after, the compositor has read it too.
        return Find(program, mwin_eventOccluded) != nullptr &&
               NowNs() - program->startNs >= SETTLE_NS;
    case phaseStillMinimized:
        return NowNs() - program->startNs >= SETTLE_NS;
    case phaseOffered:
        return OutcomeOf(program, program->probe) >= 0;
    case phaseAskMaximized:
        return ServerShell(program->server).maximizes >= 2;
    case phaseMaximized:
        return Find(program, mwin_eventRequestCompleted) != nullptr;
    case phaseHugeScale:
        return Find(program, mwin_eventScaleChanged) != nullptr;
    default:
        return false;
    }
}

static void Probe(Program* program, mwinContext* context)
{
    CHECK(mwinWindow_RequestClipboardRead(context, program->window, &program->probe) ==
              mwin_success,
          "a read of the offer asked for");
}

static int CountOf(const Program* program, mwinEventKind kind)
{
    int count = 0;
    for (int i = 0; i < program->count; i++)
    {
        count += program->records[i].kind == kind;
    }
    return count;
}

// Clicks the minimize button of the frame, and sends a configure with the
// click: the compositor has not read yet what the click asks for.
static void ClickMinimize(Server* server, const uint32_t* states, int count)
{
    struct wl_resource* buttons = ServerPartAt(server, 640 - 3 * CAPTION, -CAPTION);
    CHECK(buttons != nullptr, "the frame has its buttons");
    if (buttons == nullptr)
    {
        return;
    }
    ServerPointerEnterOn(server, buttons, 10.0, 10.0);
    ServerButton(server, BTN_LEFT, true);
    pthread_mutex_lock(&server->lock);
    wl_pointer_send_button(server->pointer, ++server->serial, 1000, BTN_LEFT,
                           WL_POINTER_BUTTON_STATE_RELEASED);
    wl_pointer_send_frame(server->pointer);
    struct wl_array array;
    wl_array_init(&array);
    for (int i = 0; i < count; i++)
    {
        *(uint32_t*)wl_array_add(&array, sizeof(uint32_t)) = states[i];
    }
    xdg_toplevel_send_configure(server->toplevel, 0, 0, &array);
    wl_array_release(&array);
    xdg_surface_send_configure(server->xdgSurface, ++server->serial);
    wl_display_flush_clients(server->display);
    pthread_mutex_unlock(&server->lock);
    ServerPointerLeaveFrom(server, buttons);
}

static void Advance(Program* program, mwinContext* context)
{
    static const uint32_t s_activated[] = {XDG_TOPLEVEL_STATE_ACTIVATED};
    static const uint32_t s_suspended[] = {XDG_TOPLEVEL_STATE_ACTIVATED,
                                           XDG_TOPLEVEL_STATE_SUSPENDED};
    static const uint32_t s_maximized[] = {XDG_TOPLEVEL_STATE_MAXIMIZED,
                                           XDG_TOPLEVEL_STATE_ACTIVATED};
    static const uint32_t s_both[] = {XDG_TOPLEVEL_STATE_FULLSCREEN, XDG_TOPLEVEL_STATE_MAXIMIZED,
                                      XDG_TOPLEVEL_STATE_ACTIVATED};
    switch (program->phase)
    {
    case phaseCreate:
        CHECK(ServerShell(program->server).maximizes == 1,
              "a window made maximized asks the compositor for it");
        CHECK(Find(program, mwin_eventFocusGained) != nullptr,
              "configured activated, it has focus");
        CHECK(mwinWindow_RequestSizeLimits(context, program->window, (mwinSize){0.0f, 0.0f},
                                           (mwinSize){300.0f, 0.0f}, nullptr) == mwin_success,
              "a largest width");
        break;
    case phaseLimits:
        CHECK(ServerShell(program->server).maxSize[1] == 0, "a free height left free");
        // Out of range: a height that leaves less than nothing once the
        // caption is taken, and sides no window's size holds exactly.
        Configure(program, 640, INT32_MIN, s_activated, 1);
        Configure(program, INT32_MAX, INT32_MAX, s_activated, 1);
        Configure(program, 640, 400 + CAPTION, s_activated, 1);
        break;
    case phaseResized:
    {
        const mwinEvent* resized = Find(program, mwin_eventResized);
        CHECK(resized->data.size.width == 640.0f && resized->data.size.height == 400.0f,
              "configures out of range change nothing, and a valid one resizes the window");
        Configure(program, 0, 0, s_suspended, 2);
        break;
    }
    case phaseOccluded:
    {
        // The frame's requests for the new size came before the
        // suspended configure was answered.
        SurfaceState caption =
            ServerSurfaceOf(program->server, ServerPartAt(program->server, 0, -CAPTION));
        SurfaceState buttons = ServerSurfaceOf(
            program->server, ServerPartAt(program->server, 640 - 3 * CAPTION, -CAPTION));
        CHECK(caption.width == 640 && caption.height == CAPTION && caption.destinationWidth == 0 &&
                  (caption.pixel == 0xFFEBEBEBu || caption.pixel == 0xFF2B2B2Bu) &&
                  buttons.width == 3 * CAPTION && buttons.height == CAPTION,
              "without the viewporter, the caption is drawn whole, the buttons over its end");
        Configure(program, 0, 0, nullptr, 0);
        break;
    }
    case phaseUnfocused:
        CHECK(mwinWindow_RequestMode(context, program->window, mwin_modeMinimized, nullptr) ==
                  mwin_success,
              "minimize");
        break;
    case phaseMinimized:
        CHECK(ModeIs(program, mwin_modeMinimized), "minimized");
        Configure(program, 0, 0, nullptr, 0);
        break;
    case phaseStillMinimized:
        CHECK(Find(program, mwin_eventModeChanged) == nullptr,
              "a configure that does not activate it leaves it minimized");
        Configure(program, 0, 0, s_activated, 1);
        break;
    case phaseRestored:
        CHECK(ModeIs(program, mwin_modeWindowed), "one that activates it restores it");
        ClickMinimize(program->server, s_suspended, 2);
        break;
    case phaseClicked:
        CHECK(ModeIs(program, mwin_modeMinimized) && CountOf(program, mwin_eventModeChanged) == 1,
              "the frame's button minimizes it, and a configure from before leaves it so");
        Configure(program, 0, 0, s_activated, 1);
        break;
    case phaseBack:
        CHECK(ModeIs(program, mwin_modeWindowed), "one from after it restores it");
        CHECK(mwinWindow_RequestMode(context, program->window, mwin_modeMaximized,
                                     &program->request) == mwin_success,
              "maximize");
        break;
    case phaseAskMaximized:
        Configure(program, 0, 0, s_maximized, 2);
        break;
    case phaseMaximized:
        CHECK(Find(program, mwin_eventRequestCompleted)->data.completion.outcome ==
                      mwin_outcomeDone &&
                  ModeIs(program, mwin_modeMaximized),
              "a maximized mode asked for and configured is done");
        Configure(program, 0, 0, s_both, 3);
        break;
    case phaseFullscreen:
        CHECK(ModeIs(program, mwin_modeBorderlessFullscreen),
              "fullscreen and maximized states together are fullscreen");
        // A maximize waits for its configure; the minimize after it
        // supersedes it and is done at once.
        CHECK(mwinWindow_RequestMode(context, program->window, mwin_modeMaximized,
                                     &program->request) == mwin_success &&
                  mwinWindow_RequestMode(context, program->window, mwin_modeMinimized,
                                         &program->minimize) == mwin_success,
              "maximize, then minimize before the configure");
        break;
    case phaseSuperseded:
        CHECK(OutcomeOf(program, program->request) == mwin_outcomeSuperseded &&
                  OutcomeOf(program, program->minimize) == mwin_outcomeDone &&
                  ModeIs(program, mwin_modeMinimized),
              "the maximize superseded, the minimize done");
        // Another client's selection, which the client hears of first.
        DataOffer(program->data, "paste", 5);
        program->offeredNs = NowNs();
        Probe(program, context);
        break;
    case phaseOffered:
        CHECK(OutcomeOf(program, program->probe) == mwin_outcomeDone, "a read of the offer");
        if (!Found(context, program->probe, "paste", 5) &&
            NowNs() - program->offeredNs < DEADLINE_NS)
        {
            // Read as empty: the offer has not reached the client yet.
            Probe(program, context);
            program->phase = phaseSuperseded;
            break;
        }
        CHECK(Found(context, program->probe, "paste", 5), "the client hears of the offer");
        // The read takes the lowest free slot, the maximize's, and waits
        // for its pipe; the configure comes before any of its bytes.
        CHECK(mwinWindow_RequestClipboardRead(context, program->window, &program->read) ==
                      mwin_success &&
                  program->read.index1 == program->request.index1,
              "a clipboard read in the maximize's slot");
        Configure(program, 0, 0, s_activated, 1);
        break;
    case phaseForgotten:
        CHECK(OutcomeOf(program, program->read) == mwin_outcomeDone &&
                  Found(context, program->read, "paste", 5) && CountCompletions(program) == 1,
              "the configure answers nothing: the read is done with the offered text");
        CHECK(ModeIs(program, mwin_modeWindowed), "the configure restores the window");
        ServerPreferBufferScale(program->server, INT32_MAX);
        break;
    default:
        CHECK(Find(program, mwin_eventScaleChanged)->data.scale.scale == (float)INT32_MAX,
              "a preferred buffer scale of the largest is the window's scale");
        break;
    }
    program->phase += 1;
    program->count = 0;
    program->startNs = NowNs();
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){640.0f, 480.0f};
    def.mode = mwin_modeMaximized;
    program->startNs = NowNs();
    return mwinCreateWindow(context, &def, &program->window, nullptr);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success && program->count < MAX_RECORDS)
    {
        program->records[program->count++] = event;
    }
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
        struct timespec pause = {0, 500000};
        // hygiene: yields between frames; the wait ends on a report, within the deadline
        (void)nanosleep(&pause, nullptr);
    }
    return program->phase == phaseDone ? mwin_frameStop : mwin_frameContinue;
}

// What a program asks for as it makes its window, before the first
// configure, and how it ends.
typedef enum EarlyAsk
{
    earlyMaximized,
    earlyRefused,
    earlyMinimized,
    earlySize,
    earlyShown,
    earlyHidden,
    // Asked of a window that is made, by a compositor that says nothing.
    lateIgnored,
    lateSame,
    earlyCount,
} EarlyAsk;

typedef struct Early
{
    Server* server;
    uint64_t startNs;
    EarlyAsk ask;
    mwinWindowId window;
    mwinRequestId request;
    int outcome;
    mwinWindowState state;
} Early;

static mwinResult EarlyInit(mwinContext* context, void* user)
{
    Early* early = user;
    early->startNs = NowNs();
    mwinWindowDef def = mwinDefaultWindowDef();
    def.visible = early->ask != earlyShown;
    mwinResult made = mwinCreateWindow(context, &def, &early->window, nullptr);
    if (made != mwin_success)
    {
        return made;
    }
    if (early->ask == lateIgnored || early->ask == lateSame)
    {
        return mwin_success;
    }
    if (early->ask == earlyShown || early->ask == earlyHidden)
    {
        return mwinWindow_RequestVisible(context, early->window, early->ask == earlyShown,
                                         &early->request);
    }
    return early->ask == earlySize
               ? mwinWindow_RequestSize(context, early->window, (mwinSize){333.0f, 222.0f},
                                        &early->request)
               : mwinWindow_RequestMode(context, early->window,
                                        early->ask == earlyMinimized ? mwin_modeMinimized
                                                                     : mwin_modeMaximized,
                                        &early->request);
}

static mwinFrameResult EarlyFrame(mwinContext* context, void* user)
{
    Early* early = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        if (event.kind == mwin_eventRequestCompleted &&
            event.data.completion.request.index1 == early->request.index1 &&
            event.data.completion.request.generation == early->request.generation)
        {
            early->outcome = (int)event.data.completion.outcome;
        }
    }
    (void)!mwinWindow_GetState(context, early->window, &early->state);
    bool late = early->ask == lateIgnored || early->ask == lateSame;
    if (late && early->state.created && early->request.index1 == 0)
    {
        mwinWindowMode mode = early->ask == lateSame ? mwin_modeWindowed : mwin_modeMaximized;
        CHECK(mwinWindow_RequestMode(context, early->window, mode, &early->request) == mwin_success,
              "a mode asked for");
    }
    struct timespec pause = {0, 500000};
    // hygiene: yields between frames; the wait ends on a report, within the deadline
    (void)nanosleep(&pause, nullptr);
    // The compositor is asked for the mode the window has too: it may be about
    // to give another.
    bool heard = early->ask != lateSame || ServerShell(early->server).unmaximizes == 1;
    bool over = early->outcome >= 0 && early->state.created && heard;
    return over || NowNs() - early->startNs > DEADLINE_NS ? mwin_frameStop : mwin_frameContinue;
}

static void CheckEarly(Server* server, EarlyAsk ask)
{
    pthread_mutex_lock(&server->lock);
    server->gathers = ask == earlyMaximized || ask == earlyRefused;
    server->refuses = ask == earlyRefused;
    pthread_mutex_unlock(&server->lock);
    Early early = {.server = server, .ask = ask, .outcome = -1};
    mwinAppDef def = mwinDefaultAppDef();
    def.init = EarlyInit;
    def.frame = EarlyFrame;
    def.user = &early;
    bool ran = mwinRun(&def) == mwin_success && early.state.created;
    if (ask == earlyMaximized)
    {
        CHECK(ran && early.outcome == mwin_outcomeDone && early.state.mode == mwin_modeMaximized,
              "a mode asked for as the window is made is done by the first configure");
    }
    else if (ask == earlyRefused)
    {
        CHECK(ran && early.outcome == mwin_outcomeDenied && early.state.mode == mwin_modeWindowed,
              "one the first configure refuses is denied by it");
    }
    else if (ask == lateIgnored)
    {
        CHECK(ran && early.outcome == mwin_outcomeDenied && early.state.mode == mwin_modeWindowed,
              "one the compositor does not answer is denied in time");
    }
    else if (ask == lateSame)
    {
        CHECK(ran && early.outcome == mwin_outcomeDone,
              "the mode the window has is done, though the compositor says nothing");
        CHECK(ServerShell(server).unmaximizes == 1, "and the compositor is asked for it");
    }
    else if (ask == earlyMinimized)
    {
        CHECK(ran && early.outcome == mwin_outcomeDenied && early.state.mode == mwin_modeWindowed,
              "minimizing a window that does not show yet is denied");
    }
    else if (ask == earlyShown)
    {
        CHECK(ran && early.outcome == mwin_outcomeDone && early.state.visible,
              "a hidden window asked to show as it is made is shown");
    }
    else if (ask == earlyHidden)
    {
        CHECK(ran && early.outcome == mwin_outcomeDone && !early.state.visible,
              "a window asked to hide before it is made is made hidden");
    }
    else
    {
        CHECK(ran && early.outcome == mwin_outcomeDone && early.state.size.width == 333.0f &&
                  early.state.size.height == 222.0f,
              "a window is made with the size asked for as it is made");
    }
    CHECK(ServerForget(server), "the program is gone from the compositor");
    pthread_mutex_lock(&server->lock);
    server->gathers = false;
    pthread_mutex_unlock(&server->lock);
}

int main(void)
{
    const char* runtime = getenv("XDG_RUNTIME_DIR");
    static Server server;
    static DataServer data;
    if (runtime == nullptr || runtime[0] == '\0')
    {
        // hygiene: no Wayland display here is a skip, and CI requires one
        return 77;
    }
    if (!ServerStart(&server, "us", ""))
    {
        printf("FAIL: the stand-in compositor did not start\n");
        return 1;
    }
    // Surfaces that hear a preferred buffer scale.
    ServerOfferCompositor6(&server);
    DataStart(&data, &server);
    // The data server writes as another client would: a read the program
    // dropped costs that writer EPIPE, and the checks say what went wrong.
    (void)signal(SIGPIPE, SIG_IGN);
    for (EarlyAsk ask = 0; ask < earlyCount; ask++)
    {
        CheckEarly(&server, ask);
    }
    static Program program;
    program = (Program){.server = &server, .data = &data};
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success, "the program runs on the test compositor");
    CHECK(!program.timedOut, "every phase completes in time");
    CHECK(program.phase == phaseDone, "every phase ran");
    ServerStop(&server);
    DataStop(&data);
    return s_failures == 0 ? 0 : 1;
}
