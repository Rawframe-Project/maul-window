// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Requests in any order, for the tests that run them against a server of
// their own (test_x11_order.c). A round is a few random steps on two
// windows: shown, hidden, each mode, styled, placed, sized, focused, a
// cursor mode, destroyed and made again, several in one frame or with
// frames between, in which the server does all, some or nothing of what has
// come, and the user has the server give a window a mode. Then the server does the rest, and:
// - every request was answered once, by what may answer it, and nothing
//   else was;
// - a mode or visibility answered done was the window's by then;
// - each window is as it was asked to be last, by the server and by its
//   state, and one that is hidden is so once it is shown too.
// A round's steps come from its seed alone, and it begins with nothing left of
// the one before; how the server's events fall between them may differ. One
// that fails is run again without
// each of its steps, and the fewest that still fail are printed. A round in
// which the machine kept a frame waiting is not judged: the backend's own
// deadlines may have passed then.
//
// Arguments: seed=N the first round's, rounds=N how many, seconds=N after
// how long to begin no other, steps=N the most
// a round has, failures=N how many to find before it stops, say=1 to print
// each step as it is taken and each notification as it comes.

#ifndef MAUL_WINDOW_TEST_ANY_ORDER_H
#define MAUL_WINDOW_TEST_ANY_ORDER_H

#include "maul-window/event.h"
#include "maul-window/input.h"
#include "maul-window/window.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define ORDER_WINDOWS  2
#define ORDER_STEPS    48
#define ORDER_REQUESTS 128
// A frame that took longer than this is the machine's doing.
#define ORDER_STALL_NS 150000000ull
// Without anything happening for this long, a round will not come right.
#define ORDER_QUIET_NS 1200000000ull
// The frames without anything happening after which one is over.
#define ORDER_QUIET_FRAMES 6
// Everything that has come, for a server's turn.
#define ORDER_ALL 1000

typedef enum StepKind
{
    stepMake,
    stepClose,
    stepShow,
    stepHide,
    stepMode,
    stepStyle,
    stepPlace,
    stepSize,
    stepFocus,
    stepCursor,
    // Not the program's: the user gives the window a mode, through the
    // server.
    stepUser,
    stepKindCount,
} StepKind;

// One step: frames in which the server does up to so many things, then what
// is asked of a window. A step that does not fit, as one of a window that
// is not there, does nothing.
typedef struct Step
{
    int frames;
    int turn;
    StepKind kind;
    int window;
    int value;
    bool visible;
} Step;

typedef struct Round
{
    uint64_t seed;
    // The server's way, from 0 to 7, for its own use.
    int way;
    int count;
    Step steps[ORDER_STEPS];
} Round;

// What a window was asked to be, in the end.
typedef struct Wanted
{
    bool there;
    bool visible;
    mwinWindowMode mode;
    // The mode the program has heard of.
    mwinWindowMode heard;
    // The mode is not known: the keyboard may have brought it back from
    // minimized.
    bool anyMode;
    // The user gave it a mode, and what the program asks may still cross it.
    bool used;
    // The program asked for a mode since, before it heard of that one.
    bool crossed;
    // The user minimized it by its own frame, as on Wayland, and the program
    // has yet to hear of it: what it asks for until then goes before that.
    bool clicked;
    // The turns in which the server did all since the program last asked for
    // anything, or was answered.
    int settled;
    mwinWindowStyle style;
    // The place and size of a list, or -1 when none was asked for.
    int place;
    int size;
    // The user may have filled the screen with it as it was being hidden.
    bool filled;
    // It was windowed and shown since it was made.
    bool plain;
    // The keyboard was asked for it last, and nothing took it away since.
    bool focused;
} Wanted;

typedef struct Asked
{
    mwinRequestId id;
    StepKind kind;
    int window;
    int value;
    bool visible;
    int answers;
    // The window was destroyed since.
    bool gone;
    // It was on its way as the user gave the window a mode.
    bool crossed;
} Asked;

typedef enum OrderPhase
{
    // The windows of the round before go.
    orderClear,
    orderSteps,
    orderEnd,
    orderShown,
} OrderPhase;

typedef struct Order Order;

// What the test of a platform gives.
typedef struct OrderServer
{
    // Starts a round.
    void (*begin)(Order* order, const Round* round);
    // Does up to so many things: how many it did.
    int (*serve)(Order* order, int most);
    // What is not as wanted of a window, or null.
    const char* (*wrong)(Order* order, mwinContext* context, int window);
    // Prints how the window is.
    void (*tell)(Order* order, mwinContext* context, int window);
    // Whether a request may be answered with an outcome that says it was not
    // done. One that may changes nothing of what is wanted when it is.
    bool (*allows)(Order* order, mwinContext* context, const Asked* asked, mwinOutcome outcome);
    // Has the user give a window a mode: false when it is not the user's to
    // change, as one that does not show.
    bool (*use)(Order* order, mwinContext* context, int window, mwinWindowMode mode);
    // The server is Wayland's: a window that shows cannot be hidden, and
    // none is minimized as it is made.
    bool wayland;
} OrderServer;

struct Order
{
    const OrderServer* server;
    void* user;
    uint64_t seed;
    int rounds;
    uint64_t endNs;
    int most;
    int failures;
    bool says;
    Round round;
    // The round that fails, while its steps are tried without, and the step
    // to try next.
    Round failing;
    bool shrinking;
    int cut;
    char why[240];
    // The round at hand failed, for that.
    bool wrong;
    OrderPhase phase;
    int at;
    int waited;
    mwinWindowId windows[ORDER_WINDOWS];
    Wanted wanted[ORDER_WINDOWS];
    Asked asked[ORDER_REQUESTS];
    int askedCount;
    // What a request was answered wrongly with, or empty.
    char wrongAnswer[200];
    uint64_t frameNs;
    uint64_t quietNs;
    int quiet;
    bool stalled;
    int done;
    int unjudged;
    int failed;
    bool over;
};

static const mwinPosition s_places[] = {{300.0f, 300.0f}, {120.0f, 90.0f}, {500.0f, 40.0f}};
static const mwinSize s_sizes[] = {{400.0f, 260.0f}, {250.0f, 310.0f}, {611.0f, 207.0f}};
static const mwinSize s_madeSize = {320.0f, 200.0f};

static const char* const s_modeNames[] = {"windowed", "fullscreen", "minimized", "maximized"};

static inline uint64_t OrderNow(void)
{
    struct timespec now;
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec;
}

// splitmix64.
static inline uint32_t Pick(uint64_t* state, uint32_t count)
{
    *state += 0x9E3779B97F4A7C15u;
    uint64_t mixed = *state;
    mixed = (mixed ^ (mixed >> 30)) * 0xBF58476D1CE4E5B9u;
    mixed = (mixed ^ (mixed >> 27)) * 0x94D049BB133111EBu;
    return (uint32_t)((mixed ^ (mixed >> 31)) % count);
}

static inline Round RoundFrom(uint64_t seed, int most)
{
    uint64_t state = seed;
    Round round = {.seed = seed, .way = (int)Pick(&state, 8)};
    round.count = 3 + (int)Pick(&state, (uint32_t)most - 2);
    // More of what changes how a window shows than of the rest.
    static const StepKind kinds[] = {
        stepMake, stepClose, stepShow,  stepShow,   stepShow, stepHide, stepHide,  stepHide,
        stepMode, stepMode,  stepMode,  stepMode,   stepMode, stepMode, stepStyle, stepPlace,
        stepSize, stepFocus, stepFocus, stepCursor, stepUser, stepUser};
    static const int turns[] = {0, 0, 1, 2, ORDER_ALL, ORDER_ALL};
    for (int i = 0; i < round.count; i++)
    {
        Step* step = &round.steps[i];
        step->frames = Pick(&state, 2) != 0 ? (int)Pick(&state, 4) : 0;
        step->turn = turns[Pick(&state, sizeof(turns) / sizeof(turns[0]))];
        step->kind = i == 0 ? stepMake : kinds[Pick(&state, sizeof(kinds) / sizeof(kinds[0]))];
        step->window = i == 0 ? 0 : (int)(Pick(&state, 3) == 0);
        step->value = (int)Pick(&state, 12);
        step->visible = Pick(&state, 3) != 0;
    }
    return round;
}

static inline mwinWindowStyle StyleOf(int value)
{
    mwinWindowStyle style = mwin_styleResizable;
    style |= (value & 1) != 0 ? mwin_styleAlwaysOnTop : 0;
    return style | ((value & 2) != 0 ? mwin_styleDecorated : 0);
}

static inline mwinCursorMode CursorOf(int value)
{
    static const mwinCursorMode modes[] = {mwin_cursorVisible, mwin_cursorCaptured,
                                           mwin_cursorHidden, mwin_cursorConfined};
    return modes[value % 4];
}

static inline void PrintStep(const Step* step)
{
    if (step->frames > 0)
    {
        (void)printf("    %d frame%s, in each the server does %s\n", step->frames,
                     step->frames == 1 ? "" : "s",
                     step->turn == 0           ? "nothing"
                     : step->turn == ORDER_ALL ? "all"
                                               : (step->turn == 1 ? "one thing" : "two things"));
    }
    (void)printf("  %c: ", 'A' + step->window);
    switch (step->kind)
    {
    case stepMake:
        (void)printf("make it %s%s\n", step->visible ? "" : "hidden ",
                     s_modeNames[step->value % 4]);
        break;
    case stepClose:
        (void)printf("destroy it\n");
        break;
    case stepShow:
        (void)printf("show\n");
        break;
    case stepHide:
        (void)printf("hide\n");
        break;
    case stepMode:
        (void)printf("%s\n", s_modeNames[step->value % 4]);
        break;
    case stepStyle:
        (void)printf("style%s%s\n", (step->value & 1) != 0 ? " above" : "",
                     (step->value & 2) != 0 ? " decorated" : " undecorated");
        break;
    case stepPlace:
        (void)printf("place %d\n", step->value % 3);
        break;
    case stepSize:
        (void)printf("size %d\n", step->value % 3);
        break;
    case stepFocus:
        (void)printf("focus\n");
        break;
    case stepUser:
        (void)printf("the user has it %s\n", s_modeNames[step->value % 4]);
        break;
    default:
        (void)printf("cursor mode %d\n", (int)CursorOf(step->value));
        break;
    }
}

static inline void Remember(Order* order, const Step* step, mwinRequestId id)
{
    if (order->askedCount < ORDER_REQUESTS)
    {
        order->asked[order->askedCount++] = (Asked){.id = id,
                                                    .kind = step->kind,
                                                    .window = step->window,
                                                    .value = step->value,
                                                    .visible = step->visible,
                                                    .crossed = order->wanted[step->window].used};
    }
}

static inline void MakeWindow(Order* order, mwinContext* context, const Step* step)
{
    mwinWindowDef def = mwinDefaultWindowDef();
    // The title tells a server which window it is.
    def.title = step->window == 0 ? "A" : "B";
    def.titleLength = 1;
    def.size = s_madeSize;
    def.mode = step->value % 4;
    def.visible = step->visible;
    mwinRequestId id;
    if (mwinCreateWindow(context, &def, &order->windows[step->window], &id) == mwin_success)
    {
        Remember(order, step, id);
        order->wanted[step->window] = (Wanted){
            .there = true,
            .visible = def.visible,
            .mode = order->server->wayland && def.mode == mwin_modeMinimized ? mwin_modeWindowed
                                                                             : def.mode,
            .heard = order->server->wayland && def.mode == mwin_modeMinimized ? mwin_modeWindowed
                                                                              : def.mode,
            .style = def.style,
            .place = -1,
            .size = -1,
            .plain = def.visible && def.mode == mwin_modeWindowed};
    }
}

static inline void CloseWindow(Order* order, mwinContext* context, int window)
{
    (void)!mwinDestroyWindow(context, order->windows[window]);
    order->wanted[window] = (Wanted){0};
    for (int i = 0; i < order->askedCount; i++)
    {
        order->asked[i].gone = order->asked[i].gone || order->asked[i].window == window;
    }
}

// What a step that was asked for changes of what is wanted.
static inline void Want(Order* order, const Step* step)
{
    Wanted* wanted = &order->wanted[step->window];
    switch (step->kind)
    {
    case stepShow:
        wanted->visible = true;
        break;
    case stepHide:
        if (wanted->visible && order->server->wayland)
        {
            // Unless it is not made yet, which the answer says.
            break;
        }
        wanted->visible = false;
        wanted->plain = false;
        // It keeps the mode the program knew of.
        wanted->anyMode = wanted->anyMode || wanted->used;
        wanted->filled = wanted->filled || wanted->used;
        wanted->focused = false;
        break;
    case stepMode:
        // Two asked for before the program hears what the user did may meet
        // it in any way.
        wanted->anyMode = wanted->crossed;
        wanted->mode = step->value % 4;
        wanted->plain = wanted->plain && wanted->mode == mwin_modeWindowed;
        wanted->focused = wanted->focused && wanted->mode != mwin_modeMinimized;
        break;
    case stepStyle:
        wanted->style = StyleOf(step->value);
        break;
    case stepPlace:
        wanted->place = step->value % 3;
        break;
    case stepFocus:
        wanted->anyMode = wanted->anyMode || wanted->mode == mwin_modeMinimized;
        // There is one keyboard: the window asked for last has it, and once
        // that goes, whichever the server chooses.
        for (int i = 0; i < ORDER_WINDOWS; i++)
        {
            order->wanted[i].focused = i == step->window;
        }
        break;
    default:
        break;
    }
}

// The user gives a window a mode. What of it holds is known only when
// nothing the program asked of the window may still be on its way.
static inline void Use(Order* order, mwinContext* context, const Step* step)
{
    Wanted* wanted = &order->wanted[step->window];
    mwinWindowMode mode = step->value % 4;
    if (!order->server->use(order, context, step->window, mode))
    {
        return;
    }
    wanted->clicked = wanted->clicked || (order->server->wayland && mode == mwin_modeMinimized);
    // What was answered may still be sent after.
    bool pending = wanted->settled < 4;
    bool hid = !wanted->visible;
    for (int i = 0; i < order->askedCount; i++)
    {
        Asked* asked = &order->asked[i];
        if (asked->window == step->window && !asked->gone)
        {
            pending = pending || asked->answers == 0;
            hid = hid || asked->kind == stepHide;
            asked->crossed = asked->crossed || asked->answers == 0;
        }
    }
    wanted->filled = wanted->filled || (hid && (pending || !wanted->visible));
    wanted->settled = 0;
    if (!wanted->visible)
    {
        // Hidden meanwhile, it keeps the mode it had as the program knew it.
        wanted->anyMode = wanted->used = true;
        wanted->plain = false;
        return;
    }
    wanted->mode = mode;
    wanted->anyMode = pending;
    wanted->used = true;
    wanted->crossed = false;
    wanted->plain = false;
    wanted->focused = false;
}

static inline void Perform(Order* order, mwinContext* context, const Step* step)
{
    bool there = order->wanted[step->window].there;
    mwinWindowId id = order->windows[step->window];
    mwinRequestId request = {0};
    mwinResult asked = mwin_errorInvalid;
    if (step->kind == stepMake && !there)
    {
        MakeWindow(order, context, step);
    }
    if (!there || step->kind == stepMake)
    {
        return;
    }
    switch (step->kind)
    {
    case stepClose:
        CloseWindow(order, context, step->window);
        return;
    case stepUser:
        Use(order, context, step);
        return;
    case stepShow:
    case stepHide:
        asked = mwinWindow_RequestVisible(context, id, step->kind == stepShow, &request);
        break;
    case stepMode:
        asked = mwinWindow_RequestMode(context, id, step->value % 4, &request);
        break;
    case stepStyle:
        asked = mwinWindow_RequestStyle(context, id, StyleOf(step->value), &request);
        break;
    case stepPlace:
        asked = mwinWindow_RequestPosition(context, id, s_places[step->value % 3], &request);
        break;
    case stepSize:
        asked = mwinWindow_RequestSize(context, id, s_sizes[step->value % 3], &request);
        break;
    case stepFocus:
        asked = mwinWindow_RequestFocus(context, id, &request);
        break;
    default:
        asked = mwinWindow_RequestCursorMode(context, id, CursorOf(step->value), &request);
        break;
    }
    if (asked == mwin_success)
    {
        mwinWindowState state = {0};
        (void)!mwinWindow_GetState(context, id, &state);
        Wanted* wanted = &order->wanted[step->window];
        bool unheard = wanted->used && state.mode != wanted->mode;
        Remember(order, step, request);
        Want(order, step);
        wanted->anyMode = wanted->anyMode || (wanted->clicked && step->kind == stepMode);
        wanted->crossed = wanted->crossed || (step->kind == stepMode && unheard);
        wanted->settled = 0;
    }
}

// Show and hide are one kind of request.
static inline StepKind RequestKind(StepKind kind)
{
    return kind == stepHide ? stepShow : kind;
}

static inline void AnsweredWrong(Order* order, const Asked* asked, const char* what)
{
    static const char* const names[stepKindCount] = {"make",  "destroy", "show", "hide",  "mode",
                                                     "style", "place",   "size", "focus", "cursor"};
    if (order->wrongAnswer[0] == '\0')
    {
        (void)snprintf(order->wrongAnswer, sizeof(order->wrongAnswer), "%c's %s request %s",
                       'A' + asked->window, names[asked->kind], what);
    }
}

// Whether a request answered done says what the window's state does by then,
// unless something asked later may have changed it since.
static inline bool SaysDone(Order* order, mwinContext* context, const Asked* asked)
{
    for (const Asked* later = asked + 1; later < order->asked + order->askedCount; later++)
    {
        if (later->window == asked->window && (later->kind == stepShow || later->kind == stepHide ||
                                               later->kind == stepMode || later->kind == stepFocus))
        {
            return true;
        }
    }
    // The user may have changed it since, too.
    mwinWindowState state = {0};
    if (asked->gone || asked->crossed ||
        mwinWindow_GetState(context, order->windows[asked->window], &state) != mwin_success)
    {
        return true;
    }
    if (asked->kind == stepMode)
    {
        // The next change may have come with the answer, after it.
        return state.mode == asked->value % 4 ||
               order->wanted[asked->window].heard == asked->value % 4;
    }
    if (asked->kind == stepShow || asked->kind == stepHide)
    {
        return state.visible == (asked->kind == stepShow) || state.mode == mwin_modeMinimized;
    }
    return asked->kind != stepMake || state.created;
}

static inline void Answer(Order* order, mwinContext* context, const mwinCompletion* completion)
{
    Asked* asked = nullptr;
    for (int i = 0; i < order->askedCount; i++)
    {
        bool same = order->asked[i].id.index1 == completion->request.index1 &&
                    order->asked[i].id.generation == completion->request.generation;
        asked = same ? &order->asked[i] : asked;
    }
    if (asked == nullptr)
    {
        const Asked none = {.kind = stepMake};
        AnsweredWrong(order, &none, "is not the one answered: nobody asked");
        return;
    }
    asked->answers += 1;
    order->wanted[asked->window].settled = 0;
    if (asked->answers > 1)
    {
        AnsweredWrong(order, asked, "answered twice");
    }
    bool again = false;
    for (const Asked* later = asked + 1; later < order->asked + order->askedCount; later++)
    {
        again = again || (later->window == asked->window &&
                          RequestKind(later->kind) == RequestKind(asked->kind));
    }
    mwinOutcome outcome = completion->outcome;
    Wanted* wanted = &order->wanted[asked->window];
    bool refused = outcome == mwin_outcomeDenied && asked->crossed && asked->kind == stepMode;
    if (refused && !asked->gone)
    {
        // The user was first, or last.
        wanted->anyMode = true;
    }
    if (outcome == mwin_outcomeDone && !asked->gone && asked->kind == stepSize)
    {
        wanted->size = asked->value % 3;
    }
    if (outcome == mwin_outcomeDone && !asked->gone && !again && asked->kind == stepHide)
    {
        wanted->visible = false;
    }
    if (outcome == mwin_outcomeSuperseded && !again)
    {
        AnsweredWrong(order, asked, "superseded by nothing");
    }
    if (outcome == mwin_outcomeCancelled && !asked->gone)
    {
        AnsweredWrong(order, asked, "cancelled with its window there");
    }
    if (outcome == mwin_outcomeDone && !SaysDone(order, context, asked))
    {
        AnsweredWrong(order, asked, "answered done before the window's state says so");
    }
    if (outcome != mwin_outcomeDone && outcome != mwin_outcomeSuperseded &&
        outcome != mwin_outcomeCancelled && asked->kind != stepCursor && !refused &&
        !order->server->allows(order, context, asked, outcome))
    {
        AnsweredWrong(order, asked, outcome == mwin_outcomeDenied ? "denied" : "refused");
    }
}

// A turn in which the server did all: after a few with nothing asked or
// answered, all that the user did is known on both sides.
static inline void Settle(Order* order, int window)
{
    Wanted* wanted = &order->wanted[window];
    bool open = false;
    for (int i = 0; i < order->askedCount; i++)
    {
        const Asked* asked = &order->asked[i];
        open = open || (asked->window == window && !asked->gone && asked->answers == 0);
    }
    wanted->settled += 1;
    if (!open && wanted->settled >= 4)
    {
        wanted->used = false;
        wanted->crossed = false;
        wanted->clicked = false;
    }
}

static inline void Begin(Order* order, const Round* round)
{
    order->round = *round;
    order->phase = orderSteps;
    order->at = 0;
    order->waited = 0;
    order->askedCount = 0;
    order->wrongAnswer[0] = '\0';
    order->wrong = false;
    order->stalled = false;
    order->quiet = 0;
    order->frameNs = 0;
    order->quietNs = OrderNow();
    order->server->begin(order, round);
}

// What is wrong once the server did all, or null.
static inline const char* WhatIsWrong(Order* order, mwinContext* context)
{
    if (order->wrongAnswer[0] != '\0')
    {
        return order->wrongAnswer;
    }
    for (int i = 0; i < order->askedCount; i++)
    {
        if (order->asked[i].answers == 0)
        {
            return "a request is not answered";
        }
    }
    for (int window = 0; window < ORDER_WINDOWS; window++)
    {
        const char* wrong =
            order->wanted[window].there ? order->server->wrong(order, context, window) : nullptr;
        if (wrong != nullptr)
        {
            return wrong;
        }
    }
    return nullptr;
}

static inline void TellRound(const Order* order, const Round* round)
{
    (void)printf("WRONG: seed=%llu way %d: %s\n", (unsigned long long)round->seed, round->way,
                 order->why);
    for (int i = 0; i < round->count; i++)
    {
        PrintStep(&round->steps[i]);
    }
}

static inline Round Without(const Round* round, int cut)
{
    Round less = *round;
    if (cut < round->count)
    {
        // The frames before it come before the next one then.
        if (cut + 1 < round->count && less.steps[cut + 1].frames == 0)
        {
            less.steps[cut + 1].frames = less.steps[cut].frames;
            less.steps[cut + 1].turn = less.steps[cut].turn;
        }
        less.count -= 1;
        memmove(&less.steps[cut], &less.steps[cut + 1],
                (size_t)(less.count - cut) * sizeof(less.steps[0]));
    }
    else
    {
        // Then without the frames before a step.
        less.steps[cut - round->count].frames = 0;
    }
    return less;
}

// Ends a round, with what is wrong or null: its windows go, and once nothing
// is left of them the next begins.
static inline void EndRound(Order* order, mwinContext* context, const char* wrong)
{
    order->wrong = wrong != nullptr;
    if (order->wrong)
    {
        (void)snprintf(order->why, sizeof(order->why), "%s, %s", wrong,
                       order->phase == orderShown ? "once shown at last" : "in the end");
    }
    for (int window = 0; window < ORDER_WINDOWS; window++)
    {
        if (order->wanted[window].there)
        {
            if (order->wrong && !order->shrinking)
            {
                order->server->tell(order, context, window);
            }
            CloseWindow(order, context, window);
        }
    }
    order->phase = orderClear;
    order->quiet = 0;
    order->quietNs = OrderNow();
}

// Takes note of a round that failed, and tries it without its last step next.
static inline void Fail(Order* order)
{
    order->failing = order->round;
    if (!order->shrinking)
    {
        order->failed += 1;
        (void)printf("a round of %d steps fails: seed=%llu: %s\n", order->round.count,
                     (unsigned long long)order->round.seed, order->why);
    }
    int all = 2 * order->round.count;
    order->cut = order->shrinking && order->cut <= all ? order->cut : all;
    order->shrinking = true;
}

// The next round: another seed's, or the failing one with one thing less.
static inline void NextRound(Order* order)
{
    if (order->wrong)
    {
        Fail(order);
    }
    while (order->shrinking && order->cut > 0)
    {
        order->cut -= 1;
        int step = order->cut - order->failing.count;
        if (step < 0 || order->failing.steps[step].frames > 0)
        {
            Round less = Without(&order->failing, order->cut);
            Begin(order, &less);
            return;
        }
    }
    if (order->shrinking)
    {
        TellRound(order, &order->failing);
        order->shrinking = false;
    }
    order->done += 1;
    bool late = order->endNs != 0 && OrderNow() >= order->endNs;
    order->over = late || order->done >= order->rounds || order->failed >= order->failures;
    if (!order->over)
    {
        Round next = RoundFrom(order->seed + (uint64_t)order->done, order->most);
        Begin(order, &next);
    }
}

// The windows are gone, and with them the last of what was asked: that was
// answered too.
static inline void Clear(Order* order, mwinContext* context)
{
    const char* wrong = WhatIsWrong(order, context);
    bool waits = wrong != nullptr && order->wrongAnswer[0] == '\0' &&
                 OrderNow() - order->quietNs < ORDER_QUIET_NS;
    if (order->quiet < ORDER_QUIET_FRAMES || waits)
    {
        return;
    }
    if (wrong != nullptr && !order->wrong && !order->stalled)
    {
        order->wrong = true;
        (void)snprintf(order->why, sizeof(order->why), "%s, with the windows gone", wrong);
    }
    NextRound(order);
}

// The server has done all it was given, or will not come right any more.
static inline void Judge(Order* order, mwinContext* context)
{
    const char* wrong = WhatIsWrong(order, context);
    uint64_t now = OrderNow();
    if (order->quiet < ORDER_QUIET_FRAMES ||
        (wrong != nullptr && order->wrongAnswer[0] == '\0' && !order->stalled &&
         now - order->quietNs < ORDER_QUIET_NS))
    {
        return;
    }
    if (order->stalled)
    {
        order->unjudged += 1;
        EndRound(order, context, nullptr);
        return;
    }
    bool hidden = false;
    for (int window = 0; window < ORDER_WINDOWS && order->phase == orderEnd; window++)
    {
        hidden = hidden || (order->wanted[window].there && !order->wanted[window].visible);
    }
    if (wrong != nullptr || !hidden)
    {
        EndRound(order, context, wrong);
        return;
    }
    for (int window = 0; window < ORDER_WINDOWS; window++)
    {
        if (order->wanted[window].there && !order->wanted[window].visible)
        {
            Perform(order, context, &(Step){.kind = stepShow, .window = window});
        }
    }
    order->phase = orderShown;
    order->quiet = 0;
    order->quietNs = now;
}

static inline mwinResult OrderInit(mwinContext* context, void* user)
{
    (void)context;
    Order* order = user;
    Round first = RoundFrom(order->seed, order->most);
    Begin(order, &first);
    return mwin_success;
}

static inline mwinFrameResult OrderFrame(mwinContext* context, void* user)
{
    Order* order = user;
    uint64_t now = OrderNow();
    order->stalled =
        order->stalled || (order->frameNs != 0 && now - order->frameNs > ORDER_STALL_NS);
    order->frameNs = now;
    int happened = 0;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        happened += 1;
        if (order->says)
        {
            (void)printf(
                "      heard: window %u, event %d, value %d of request %u\n", event.window.index1,
                (int)event.kind,
                event.kind == mwin_eventRequestCompleted ? (int)event.data.completion.outcome
                                                         : (int)event.data.mode,
                event.kind == mwin_eventRequestCompleted ? event.data.completion.request.index1
                                                         : 0);
        }
        for (int i = 0; i < ORDER_WINDOWS && event.kind == mwin_eventModeChanged; i++)
        {
            bool its = event.window.index1 == order->windows[i].index1 &&
                       event.window.generation == order->windows[i].generation;
            order->wanted[i].heard = its ? event.data.mode : order->wanted[i].heard;
            order->wanted[i].clicked =
                order->wanted[i].clicked && !(its && event.data.mode == mwin_modeMinimized);
        }
        if (event.kind == mwin_eventRequestCompleted)
        {
            Answer(order, context, &event.data.completion);
        }
    }
    if (order->phase != orderSteps)
    {
        happened += order->server->serve(order, ORDER_ALL);
        order->quiet = happened > 0 ? 0 : order->quiet + 1;
        order->quietNs = happened > 0 ? now : order->quietNs;
        (order->phase == orderClear ? Clear : Judge)(order, context);
    }
    while (order->phase == orderSteps && !order->over)
    {
        const Step* step = &order->round.steps[order->at];
        if (order->at < order->round.count && order->waited < step->frames)
        {
            (void)order->server->serve(order, step->turn);
            for (int i = 0; i < ORDER_WINDOWS && step->turn == ORDER_ALL; i++)
            {
                Settle(order, i);
            }
            order->waited += 1;
            break;
        }
        if (order->at == order->round.count)
        {
            order->phase = orderEnd;
            order->quiet = 0;
            order->quietNs = now;
            break;
        }
        if (order->says)
        {
            PrintStep(step);
        }
        Perform(order, context, step);
        order->at += 1;
        order->waited = 0;
    }
    struct timespec pause = {0, 50000};
    // hygiene: yields between frames; a round ends on a report, within its deadline
    (void)nanosleep(&pause, nullptr);
    return order->over ? mwin_frameStop : mwin_frameContinue;
}

// Runs the rounds the arguments ask for. True when none failed, and nearly
// all were judged.
static inline bool RunOrder(Order* order, int argc, char** argv)
{
    order->seed = 1;
    order->rounds = 400;
    order->most = 14;
    order->failures = 1;
    for (int i = 1; i < argc; i++)
    {
        const char* value = strchr(argv[i], '=');
        unsigned long long number = value != nullptr ? strtoull(value + 1, nullptr, 10) : 0;
        if (strncmp(argv[i], "seed=", 5) == 0)
        {
            order->seed = number;
        }
        else if (strncmp(argv[i], "rounds=", 7) == 0)
        {
            order->rounds = (int)number;
        }
        else if (strncmp(argv[i], "seconds=", 8) == 0)
        {
            order->endNs = OrderNow() + number * 1000000000u;
        }
        else if (strncmp(argv[i], "steps=", 6) == 0 && number >= 3 && number <= ORDER_STEPS)
        {
            order->most = (int)number;
        }
        else if (strncmp(argv[i], "say=", 4) == 0)
        {
            order->says = number != 0;
        }
        else if (strncmp(argv[i], "failures=", 9) == 0)
        {
            order->failures = (int)number;
        }
    }
    uint64_t startNs = OrderNow();
    mwinAppDef def = mwinDefaultAppDef();
    def.init = OrderInit;
    def.frame = OrderFrame;
    def.user = order;
    bool ran = mwinRun(&def) == mwin_success && order->over;
    (void)printf("%d rounds from seed=%llu in %.1f s, %d not judged, %d wrong\n", order->done,
                 (unsigned long long)order->seed, (double)(OrderNow() - startNs) / 1e9,
                 order->unjudged, order->failed);
    // A machine that stalls in more than every tenth proves nothing.
    bool proves = order->unjudged * 10 <= order->done;
    if (!proves)
    {
        (void)printf("too many rounds were not judged: this run proves nothing\n");
    }
    return ran && order->failed == 0 && proves;
}

#endif // MAUL_WINDOW_TEST_ANY_ORDER_H
