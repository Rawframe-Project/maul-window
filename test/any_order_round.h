// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The rounds of any_order.h: their steps, from a seed alone.

#ifndef MAUL_WINDOW_TEST_ANY_ORDER_ROUND_H
#define MAUL_WINDOW_TEST_ANY_ORDER_ROUND_H

#include "maul-window/input.h"
#include "maul-window/window.h"

#include <stdio.h>
#include <string.h>

#define ORDER_STEPS 48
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

// One step: frames in which the server does up to so many things, so many of
// them or for so long, then what is asked of a window. A step that does not fit, as one of a window
// that is not there, does nothing.
typedef struct Step
{
    int frames;
    int turn;
    // How long they go on at least, in milliseconds.
    int pauseMs;
    StepKind kind;
    int window;
    int value;
    bool visible;
} Step;

typedef struct Round
{
    uint64_t seed;
    // The server's way, from 0 to 15, for its own use.
    int way;
    int count;
    Step steps[ORDER_STEPS];
} Round;

// The sizes that a window is asked for.
#define ORDER_SIZES 4

static const char* const s_modeNames[] = {"windowed", "fullscreen", "minimized", "maximized"};

// splitmix64.
static inline uint32_t Pick(uint64_t* state, uint32_t count)
{
    *state += 0x9E3779B97F4A7C15u;
    uint64_t mixed = *state;
    mixed = (mixed ^ (mixed >> 30)) * 0xBF58476D1CE4E5B9u;
    mixed = (mixed ^ (mixed >> 27)) * 0x94D049BB133111EBu;
    return (uint32_t)((mixed ^ (mixed >> 31)) % count);
}

// Has every other size asked for followed by the one that the window had before:
// of a former size a late answer looks like one to what was asked last.
static inline void GoBack(Round* round, uint64_t* state)
{
    int had[2] = {ORDER_SIZES - 1, ORDER_SIZES - 1};
    for (int i = 1; i < round->count; i++)
    {
        Step* step = &round->steps[i];
        if (step->kind != stepSize)
        {
            continue;
        }
        int before = had[step->window];
        had[step->window] = step->value % ORDER_SIZES;
        if (i + 1 < round->count && Pick(state, 2) != 0)
        {
            round->steps[i + 1].kind = stepSize;
            round->steps[i + 1].window = step->window;
            round->steps[i + 1].value = before;
        }
    }
}

// A seed's round; of its steps so many in a hundred wait for up to two
// seconds first, and the rest is the same with and without.
static inline Round RoundFrom(uint64_t seed, int most, int pauses)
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
    for (int i = 1; i < round.count && pauses > 0; i++)
    {
        bool waits = Pick(&state, 100) < (uint32_t)pauses;
        round.steps[i].pauseMs = waits ? 1 + (int)Pick(&state, 2000) : 0;
    }
    round.way += 8 * (int)Pick(&state, 2);
    GoBack(&round, &state);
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
    if (step->frames > 0 || step->pauseMs > 0)
    {
        (void)printf("    %d frame%s and %d ms, in each the server does %s\n", step->frames,
                     step->frames == 1 ? "" : "s", step->pauseMs,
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
        (void)printf("size %d\n", step->value % ORDER_SIZES);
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

static inline Round Without(const Round* round, int cut)
{
    Round less = *round;
    if (cut < round->count)
    {
        // The frames before it come before the next one then.
        if (cut + 1 < round->count && less.steps[cut + 1].frames == 0 &&
            less.steps[cut + 1].pauseMs == 0)
        {
            less.steps[cut + 1].frames = less.steps[cut].frames;
            less.steps[cut + 1].turn = less.steps[cut].turn;
            less.steps[cut + 1].pauseMs = less.steps[cut].pauseMs;
        }
        less.count -= 1;
        memmove(&less.steps[cut], &less.steps[cut + 1],
                (size_t)(less.count - cut) * sizeof(less.steps[0]));
    }
    else
    {
        // Then without the frames before a step.
        less.steps[cut - round->count].frames = 0;
        less.steps[cut - round->count].pauseMs = 0;
    }
    return less;
}

#endif // MAUL_WINDOW_TEST_ANY_ORDER_ROUND_H
