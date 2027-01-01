// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The size of a windowed Wayland window, which the program asks for and a
// configure names, against the test compositor of wayland_server.h, which
// counts a size of the client's only once it was shown:
// - one sent before the compositor had read the request does not undo it;
// - nor does one that repeats the size before until the new one was shown,
//   whether it tells of another state, answers another request or neither;
// - one of a tiled window or of one that the user sizes is taken at once, and
//   every one is once the size was shown, or half a second later where nothing
//   is;
// - one that names the window's own size ends none of this: the window may
//   have gone to another size and back, and the other is still to come;
// - one that the compositor never knew, as the window filled the screen first,
//   is what the window comes back to, each side cut where there is less room
//   for it than before, and not below the least size;
// - a size taken back is told once.
// Skipped (exit status 77) without XDG_RUNTIME_DIR or xkb data.

#include "test_harness.h"
#include "wayland_server.h"

#include "maul-window/event.h"

#include <stdint.h>
#include <stdio.h>
#include <time.h>

#define DEADLINE_NS 5000000000ull
// Longer than the library waits for a size to be shown.
#define HIDDEN_NS 700000000ull

#define ACTIVE   (1u << XDG_TOPLEVEL_STATE_ACTIVATED)
#define MAXIMIZE (1u << XDG_TOPLEVEL_STATE_MAXIMIZED)
#define RESIZES  (1u << XDG_TOPLEVEL_STATE_RESIZING)
#define TILED    (1u << XDG_TOPLEVEL_STATE_TILED_LEFT)

// When the compositor sends its configure: with nothing asked, before it reads
// the request, once it has, once the size was shown too, or half a second
// later with nothing shown; or once it has read two, of which the first is the
// size it names and the second the one before, which it named unread. Or with
// nothing asked as well, and how large a window can be from then on: as large
// as the screen, lower by a panel, or as another smaller screen, the last also
// with a least size that does not fit there.
typedef enum When
{
    whenNothing,
    whenUnread,
    whenRead,
    whenShown,
    whenHidden,
    whenBack,
    whenLarge,
    whenPanel,
    whenSmall,
    whenLeast,
} When;

typedef struct Step
{
    When when;
    mwinSize asked;
    // A request beside the size, for a mode that the compositor refuses.
    bool mode;
    int32_t named[2];
    uint32_t states;
    mwinSize expected;
    // How often the window is told that it is sized.
    int sized;
    const char* what;
} Step;

static const Step s_steps[] = {
    {whenNothing,
     {0.0f, 0.0f},
     false,
     {640, 400},
     ACTIVE,
     {640.0f, 400.0f},
     1,
     "a size of its own accord"},
    {whenUnread,
     {500.0f, 300.0f},
     false,
     {640, 400},
     ACTIVE,
     {500.0f, 300.0f},
     1,
     "one sent before the request was read"},
    {whenRead,
     {520.0f, 310.0f},
     false,
     {500, 300},
     0,
     {520.0f, 310.0f},
     1,
     "the one before, told with another state"},
    {whenRead,
     {540.0f, 320.0f},
     true,
     {520, 310},
     0,
     {540.0f, 320.0f},
     1,
     "the one before, as a mode is refused"},
    {whenRead,
     {560.0f, 330.0f},
     false,
     {540, 320},
     0,
     {560.0f, 330.0f},
     1,
     "the one before, told for no other reason"},
    {whenShown,
     {500.0f, 300.0f},
     false,
     {640, 400},
     ACTIVE,
     {640.0f, 400.0f},
     2,
     "another, once its own was shown"},
    {whenHidden,
     {500.0f, 300.0f},
     false,
     {640, 400},
     0,
     {640.0f, 400.0f},
     2,
     "another, where nothing is shown"},
    {whenBack,
     {640.0f, 400.0f},
     false,
     {500, 300},
     0,
     {640.0f, 400.0f},
     1,
     "one it went to and back from"},
    {whenUnread,
     {500.0f, 300.0f},
     false,
     {640, 800},
     TILED | ACTIVE,
     {640.0f, 800.0f},
     2,
     "that of a tiled window"},
    {whenUnread,
     {500.0f, 300.0f},
     false,
     {650, 410},
     RESIZES | ACTIVE,
     {650.0f, 410.0f},
     2,
     "that the user gives it"},
    {whenRead,
     {500.5f, 300.25f},
     false,
     {501, 300},
     0,
     {500.5f, 300.25f},
     1,
     "its own in whole units"},
    {whenUnread, {510.0f, 305.0f}, false, {0, 0}, ACTIVE, {510.0f, 305.0f}, 1, "left to it"},
    {whenNothing,
     {0.0f, 0.0f},
     false,
     {1280, 800},
     MAXIMIZE | ACTIVE,
     {1280.0f, 800.0f},
     1,
     "the screen's, maximized"},
    {whenLarge,
     {0.0f, 0.0f},
     false,
     {510, 305},
     ACTIVE,
     {510.0f, 305.0f},
     1,
     "and back from there"},
    {whenUnread,
     {1000.0f, 700.0f},
     false,
     {1280, 800},
     MAXIMIZE | ACTIVE,
     {1280.0f, 800.0f},
     2,
     "maximized before it knew the size"},
    {whenNothing,
     {0.0f, 0.0f},
     false,
     {510, 305},
     ACTIVE,
     {1000.0f, 700.0f},
     1,
     "the one before, back from there"},
    {whenUnread,
     {1100.0f, 750.0f},
     false,
     {1280, 800},
     MAXIMIZE | ACTIVE,
     {1280.0f, 800.0f},
     2,
     "maximized before it knew another"},
    {whenSmall,
     {0.0f, 0.0f},
     false,
     {790, 590},
     ACTIVE,
     {800.0f, 600.0f},
     1,
     "back on a smaller monitor"},
    {whenLarge, {0.0f, 0.0f}, false, {800, 600}, ACTIVE, {800.0f, 600.0f}, 0, "more room alone"},
    {whenUnread,
     {1300.0f, 790.0f},
     false,
     {1280, 800},
     MAXIMIZE | ACTIVE,
     {1280.0f, 800.0f},
     2,
     "maximized before it knew one too wide"},
    {whenPanel,
     {0.0f, 0.0f},
     false,
     {800, 600},
     ACTIVE,
     {1300.0f, 760.0f},
     1,
     "back as a panel came"},
    {whenUnread,
     {1300.0f, 790.0f},
     false,
     {1280, 800},
     MAXIMIZE | ACTIVE,
     {1280.0f, 800.0f},
     2,
     "maximized again"},
    {whenLarge,
     {0.0f, 0.0f},
     false,
     {800, 600},
     ACTIVE,
     {1300.0f, 790.0f},
     1,
     "back as the panel went"},
    {whenUnread,
     {1100.0f, 750.0f},
     false,
     {1280, 800},
     MAXIMIZE | ACTIVE,
     {1280.0f, 800.0f},
     2,
     "maximized with the panel gone"},
    {whenLeast,
     {0.0f, 0.0f},
     false,
     {800, 600},
     ACTIVE,
     {900.0f, 600.0f},
     1,
     "back with a least size"},
};

#define STEPS ((int)(sizeof(s_steps) / sizeof(s_steps[0])))

typedef enum Phase
{
    phaseAsk,
    phaseConfigure,
    phaseLook,
} Phase;

typedef struct Program
{
    Server* server;
    mwinWindowId window;
    int step;
    Phase phase;
    uint64_t phaseNs;
    int frames;
    int sized;
} Program;

static uint64_t NowNs(void)
{
    struct timespec now;
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec;
}

static void Go(Program* program, Phase phase)
{
    program->phase = phase;
    program->phaseNs = NowNs();
    program->frames = 0;
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    mwinWindowDef def = mwinDefaultWindowDef();
    def.style = mwin_styleResizable;
    def.size = (mwinSize){300.0f, 200.0f};
    Go(program, phaseAsk);
    return mwinCreateWindow(context, &def, &program->window, nullptr);
}

// Asks for what the step asks for. A compositor that is not to read it yet is
// held until it has sent its configure.
static void Ask(mwinContext* context, Program* program)
{
    const Step* step = &s_steps[program->step];
    program->sized = 0;
    if (step->when == whenUnread || step->when == whenBack)
    {
        pthread_mutex_lock(&program->server->lock);
    }
    if (step->when == whenBack)
    {
        const mwinSize other = {(float)step->named[0], (float)step->named[1]};
        CHECK(mwinWindow_RequestSize(context, program->window, other, nullptr) == mwin_success,
              "another size asked for");
        ServerSendConfigure(program->server, (int32_t)step->asked.width,
                            (int32_t)step->asked.height, nullptr, 0);
    }
    if (step->when < whenLarge && step->when != whenNothing)
    {
        CHECK(mwinWindow_RequestSize(context, program->window, step->asked, nullptr) ==
                  mwin_success,
              "a size asked for");
    }
    if (step->when == whenLeast)
    {
        CHECK(mwinWindow_RequestSizeLimits(context, program->window, (mwinSize){900.0f, 500.0f},
                                           (mwinSize){0.0f, 0.0f}, nullptr) == mwin_success,
              "a least size");
    }
    if (step->mode)
    {
        CHECK(mwinWindow_RequestMode(context, program->window, mwin_modeMaximized, nullptr) ==
                  mwin_success,
              "a mode asked for");
    }
    if (step->when == whenBack)
    {
        pthread_mutex_unlock(&program->server->lock);
    }
}

// Has the compositor send the step's configure, once it is its time.
static bool Configure(Program* program)
{
    const Step* step = &s_steps[program->step];
    bool due =
        step->when == whenHidden ? NowNs() - program->phaseNs > HIDDEN_NS : program->frames >= 20;
    if (step->when == whenUnread)
    {
        // Sent by now, and not read.
        due = program->frames >= 2;
    }
    if (!due)
    {
        return false;
    }
    if (step->when != whenUnread)
    {
        pthread_mutex_lock(&program->server->lock);
    }
    if (step->when == whenShown)
    {
        CHECK(ServerShowFrames(program->server) > 0, "a picture was waited for");
    }
    uint32_t states[32];
    int count = 0;
    for (uint32_t state = 0; state < 32; state++)
    {
        if ((step->states & (1u << state)) != 0)
        {
            states[count++] = state;
        }
    }
    if (step->when >= whenLarge)
    {
        bool small = step->when == whenSmall || step->when == whenLeast;
        int32_t height = step->when == whenPanel ? 760 : (small ? 600 : 800);
        xdg_toplevel_send_configure_bounds(program->server->toplevel, small ? 800 : 1280, height);
    }
    ServerSendConfigure(program->server, step->named[0], step->named[1], states, count);
    pthread_mutex_unlock(&program->server->lock);
    return true;
}

static void Look(Program* program, const mwinWindowState* state)
{
    const Step* step = &s_steps[program->step];
    bool right = state->size.width == step->expected.width &&
                 state->size.height == step->expected.height && program->sized == step->sized;
    if (!right)
    {
        (void)printf("WRONG: step %d: %.2f by %.2f, sized %d times\n", program->step,
                     (double)state->size.width, (double)state->size.height, program->sized);
    }
    CHECK(right, step->what);
    // Nothing of this step is left to the next.
    pthread_mutex_lock(&program->server->lock);
    (void)ServerShowFrames(program->server);
    wl_display_flush_clients(program->server->display);
    pthread_mutex_unlock(&program->server->lock);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        program->sized += event.kind == mwin_eventResized;
    }
    mwinWindowState state = {0};
    (void)!mwinWindow_GetState(context, program->window, &state);
    program->frames += 1;
    struct timespec pause = {0, 1000000};
    // hygiene: yields between frames; the wait ends on a report, within the deadline
    (void)nanosleep(&pause, nullptr);
    if (NowNs() - program->phaseNs > DEADLINE_NS)
    {
        (void)printf("timed out at step %d\n", program->step);
        return mwin_frameStop;
    }
    if (program->phase == phaseAsk && state.created && program->frames >= 20)
    {
        Ask(context, program);
        Go(program, phaseConfigure);
    }
    else if (program->phase == phaseConfigure && Configure(program))
    {
        Go(program, phaseLook);
    }
    else if (program->phase == phaseLook && program->frames >= 30)
    {
        Look(program, &state);
        program->step += 1;
        Go(program, phaseAsk);
    }
    return program->step == STEPS ? mwin_frameStop : mwin_frameContinue;
}

int main(void)
{
    const char* runtime = getenv("XDG_RUNTIME_DIR");
    static Server server;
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
    Program program = {.server = &server};
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success && program.step == STEPS, "every step ran");
    ServerStop(&server);
    return s_failures == 0 ? 0 : 1;
}
