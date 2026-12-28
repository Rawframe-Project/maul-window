// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Where a program's frames come from on macOS 14 and later, against a
// stand-in for the main screen's display link, which a test can silence
// as a sleeping display does: frames come though the link never ticked,
// from the link alone once it ticks, and again while it is silent. A stop
// ends the run with the link silent. That a sleeping display silences the
// real link is not exercised here.

#include "test_harness.h"

#include "maul-window/context.h"

#import <AppKit/AppKit.h>
#include <objc/runtime.h>
#include <time.h>

#define DEADLINE_NS 20000000000ull
// The frames or ticks each phase waits for.
#define ENOUGH 30

// The stand-in: ticks at 60 Hz from a timer of its own, unless silent.
@interface StandInLink : NSObject
{
  @public
    id target;
    SEL selector;
    NSTimer* timer;
    bool silent;
    bool gone;
    int ticks;
}
@end

@implementation StandInLink
- (void)addToRunLoop:(NSRunLoop*)loop forMode:(NSRunLoopMode)mode
{
    timer = [[NSTimer timerWithTimeInterval:1.0 / 60.0
                                     target:self
                                   selector:@selector(fire:)
                                   userInfo:nil
                                    repeats:YES] retain];
    [loop addTimer:timer forMode:mode];
}

- (void)fire:(NSTimer*)sender
{
    (void)sender;
    if (!silent)
    {
        ticks++;
        [target performSelector:selector withObject:self];
    }
}

- (void)invalidate
{
    [timer invalidate];
    gone = true;
}
@end

typedef enum Phase
{
    phaseNeverTicked,
    phaseTicking,
    phaseSilent,
    phaseDone,
} Phase;

typedef struct Program
{
    Phase phase;
    int frames;
    int framesAtStart;
    int ticksAtStart;
    uint64_t startNs;
    bool timedOut;
} Program;

static StandInLink* s_link;

static id MakeLink(id screen, SEL command, id target, SEL selector)
{
    (void)screen;
    (void)command;
    s_link->target = target;
    s_link->selector = selector;
    return s_link;
}

static uint64_t NowNs(void)
{
    struct timespec now;
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000ull + (uint64_t)now.tv_nsec;
}

static mwinResult Init(mwinContext* context, void* user)
{
    (void)context;
    ((Program*)user)->startNs = NowNs();
    return mwin_success;
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    (void)context;
    Program* program = user;
    program->frames++;
    int frames = program->frames - program->framesAtStart;
    int ticks = s_link->ticks - program->ticksAtStart;
    bool ready = (program->phase == phaseTicking ? ticks : frames) >= ENOUGH;
    if (!ready)
    {
        program->timedOut = NowNs() - program->startNs > DEADLINE_NS;
        return program->timedOut ? mwin_frameStop : mwin_frameContinue;
    }
    if (program->phase == phaseTicking)
    {
        // A stall of the machine may let the timer in now and then; a
        // timer that ran beside the link would double the frames.
        CHECK(frames - ticks < ENOUGH / 2, "a ticking link gives the frames alone");
    }
    else
    {
        CHECK(ticks == 0, "a silent link gave none of the frames");
    }
    program->phase += 1;
    program->framesAtStart = program->frames;
    program->ticksAtStart = s_link->ticks;
    s_link->silent = program->phase != phaseTicking;
    return program->phase == phaseDone ? mwin_frameStop : mwin_frameContinue;
}

int main(void)
{
    static Program program;
    setvbuf(stdout, nullptr, _IONBF, 0);
    @autoreleasepool
    {
        [NSApplication sharedApplication];
        s_link = [[StandInLink alloc] init];
        s_link->silent = true;
        Method method =
            class_getInstanceMethod([NSScreen class], @selector(displayLinkWithTarget:selector:));
        CHECK(method != nullptr, "NSScreen gives display links, from macOS 14 on");
        if (method == nullptr)
        {
            return 1;
        }
        method_setImplementation(method, (IMP)MakeLink);
        mwinAppDef def = mwinDefaultAppDef();
        def.init = Init;
        def.frame = Frame;
        def.user = &program;
        CHECK(mwinRun(&def) == mwin_success, "the program runs on macOS");
        CHECK(!program.timedOut && program.phase == phaseDone, "every phase came in time");
        CHECK(s_link->target != nil && s_link->gone, "the link was asked for and let go");
        printf("%d frames, %d of them the link's\n", program.frames, s_link->ticks);
    }
    return s_failures == 0 ? 0 : 1;
}
