// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The comparison harnesses' shared driver (bench.h).

#include "bench.h"

#include "inject.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum
{
    // Frames before a case starts: the window shows and settles.
    WARM_FRAMES = 120,
    // The frame case: runs of frames, the best one's average kept.
    RUNS = 5,
    // The event cases: frames with a batch, each beside a frame without.
    PAIRS = 400,
    // The create case: windows made before the samples, and samples.
    CREATE_WARM = 5,
    CREATE_SAMPLES = 40,
    // How long a case waits for a window to show or a pad to be found.
    PATIENCE_NS = 10000000000,
};

typedef enum Phase
{
    phaseWarm,
    phaseCalibrate,
    phaseRun,
    phaseFindPad,
    phaseIdle,
    phaseBusy,
    phaseCreate,
    phaseShowing,
    phaseDone,
} Phase;

struct Bench
{
    BenchCase which;
    const char* name;
    const char* library;
    BenchRival rival;
    Injector injector;
    Phase phase;
    int ticks;
    bool failed;
    uint64_t mark;
    uint64_t since;
    // The frame case.
    int count;
    int run;
    double best;
    // The event and create cases' samples, in nanoseconds.
    double busy[PAIRS];
    double idle[PAIRS];
    int samples;
    int pending;
    long delivered;
};

static const struct
{
    const char* name;
    BenchCase which;
} s_cases[] = {
    {"frame", benchFrame}, {"create", benchCreate}, {"keys", benchKeys},
    {"mouse", benchMouse}, {"pad", benchPad},       {"lookup", benchLookup},
};

static uint64_t Now(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec;
}

static int Ascending(const void* a, const void* b)
{
    double x = *(const double*)a;
    double y = *(const double*)b;
    return (x > y) - (x < y);
}

static double Median(double* values, int count)
{
    qsort(values, (size_t)count, sizeof(double), Ascending);
    return count % 2 == 1 ? values[count / 2] : (values[count / 2 - 1] + values[count / 2]) / 2.0;
}

static bool Fail(Bench* bench, const char* why)
{
    printf("%-7s %-5s failed: %s\n", bench->name, bench->library, why);
    bench->failed = true;
    bench->phase = phaseDone;
    return false;
}

Bench* BenchStart(int argc, char** argv, const char* library, BenchRival rival)
{
    const char* name = argc == 2 ? argv[1] : "";
    for (size_t i = 0; i < sizeof(s_cases) / sizeof(s_cases[0]); i++)
    {
        if (strcmp(name, s_cases[i].name) != 0)
        {
            continue;
        }
        static Bench bench;
        bench = (Bench){.which = s_cases[i].which,
                        .name = s_cases[i].name,
                        .library = library,
                        .rival = rival,
                        .best = 1e30};
        BenchCase which = bench.which;
        if ((which == benchKeys || which == benchMouse || which == benchPad) &&
            !InjectStart(&bench.injector, which == benchPad))
        {
            (void)Fail(&bench, which == benchPad ? "no writable /dev/uinput" : "no injector");
            return nullptr;
        }
        return &bench;
    }
    fprintf(stderr, "usage: %s frame | create | keys | mouse | pad | lookup\n", argv[0]);
    return nullptr;
}

BenchCase BenchCaseOf(const Bench* bench)
{
    return bench->which;
}

void BenchCount(Bench* bench, int events)
{
    bench->pending += events;
}

static bool TickFrame(Bench* bench, uint64_t now)
{
    if (bench->phase == phaseCalibrate)
    {
        // As many frames a run as take about 0.2 s, at least 100.
        if (++bench->ticks < 100)
        {
            return true;
        }
        double once = (double)(now - bench->mark) / bench->ticks;
        bench->count = once > 0.0 && 2e8 / once > 100 ? (int)(2e8 / once) : 100;
        bench->phase = phaseRun;
        bench->ticks = 0;
        bench->mark = now;
        return true;
    }
    if (++bench->ticks < bench->count)
    {
        return true;
    }
    double average = (double)(now - bench->mark) / bench->count;
    bench->best = average < bench->best ? average : bench->best;
    bench->ticks = 0;
    bench->mark = now;
    if (++bench->run < RUNS)
    {
        return true;
    }
    printf("%-7s %-5s %10.3f us a frame\n", bench->name, bench->library, bench->best / 1000.0);
    bench->phase = phaseDone;
    return false;
}

static InjectCommand CommandOf(BenchCase which)
{
    return which == benchKeys ? injectKeys : which == benchMouse ? injectMouse : injectPad;
}

static bool TickEvents(Bench* bench, uint64_t now)
{
    if (bench->phase == phaseFindPad)
    {
        if (bench->rival.padFound(bench->rival.self))
        {
            bench->pending = 0;
            bench->phase = phaseIdle;
            bench->mark = Now();
            return true;
        }
        return now - bench->since < PATIENCE_NS || Fail(bench, "the pad was never found");
    }
    if (bench->phase == phaseBusy)
    {
        bench->busy[bench->samples] = (double)(now - bench->mark);
        bench->delivered += bench->pending;
        bench->pending = 0;
        bench->phase = phaseIdle;
        bench->mark = Now();
        return true;
    }
    // A frame without a batch, then the next batch.
    if (bench->ticks > 0)
    {
        bench->idle[bench->samples++] = (double)(now - bench->mark);
    }
    bench->ticks = 1;
    if (bench->samples == PAIRS)
    {
        double busy = Median(bench->busy, PAIRS);
        double idle = Median(bench->idle, PAIRS);
        printf("%-7s %-5s %10.3f us an event  (%.1f of %d a batch reported; frames %.3f us "
               "with, %.3f us without)\n",
               bench->name, bench->library, (busy - idle) / BENCH_BATCH / 1000.0,
               (double)bench->delivered / PAIRS, BENCH_BATCH, busy / 1000.0, idle / 1000.0);
        bench->phase = phaseDone;
        return false;
    }
    bench->pending = 0;
    if (!Inject(&bench->injector, CommandOf(bench->which)))
    {
        return Fail(bench, "the injector failed");
    }
    bench->phase = phaseBusy;
    bench->mark = Now();
    return true;
}

static bool TickCreate(Bench* bench, uint64_t now)
{
    BenchRival* rival = &bench->rival;
    if (bench->phase == phaseCreate)
    {
        bench->mark = Now();
        rival->create(rival->self);
        bench->phase = phaseShowing;
        return true;
    }
    if (!rival->shown(rival->self))
    {
        return now - bench->mark < PATIENCE_NS || Fail(bench, "the window never showed");
    }
    rival->destroy(rival->self);
    double taken = (double)(Now() - bench->mark);
    if (++bench->ticks > CREATE_WARM)
    {
        bench->busy[bench->samples++] = taken;
    }
    bench->phase = phaseCreate;
    if (bench->samples < CREATE_SAMPLES)
    {
        return true;
    }
    printf("%-7s %-5s %10.3f us a window\n", bench->name, bench->library,
           Median(bench->busy, CREATE_SAMPLES) / 1000.0);
    bench->phase = phaseDone;
    return false;
}

bool BenchTick(Bench* bench)
{
    uint64_t now = Now();
    if (bench->phase == phaseDone)
    {
        return false;
    }
    if (bench->phase == phaseWarm)
    {
        int warm = bench->which == benchCreate ? 2 : WARM_FRAMES;
        if (++bench->ticks < warm)
        {
            return true;
        }
        bench->ticks = 0;
        bench->mark = now;
        bench->since = now;
        switch (bench->which)
        {
        case benchFrame:
            bench->phase = phaseCalibrate;
            return true;
        case benchCreate:
            bench->phase = phaseCreate;
            return true;
        case benchKeys:
        case benchMouse:
            if (!Inject(&bench->injector, injectFocus))
            {
                return Fail(bench, "no window under the pointer");
            }
            bench->phase = phaseIdle;
            bench->mark = Now();
            return true;
        case benchPad:
            if (!Inject(&bench->injector, injectMakePad))
            {
                return Fail(bench, "the virtual pad could not be made");
            }
            bench->phase = phaseFindPad;
            return true;
        default:
            return Fail(bench, "not a frame case");
        }
    }
    switch (bench->which)
    {
    case benchFrame:
        return TickFrame(bench, now);
    case benchCreate:
        return TickCreate(bench, now);
    default:
        return TickEvents(bench, now);
    }
}

void BenchLookup(Bench* bench, bool (*lookup)(int index), int hits)
{
    int found = 0;
    for (int i = 0; i < BENCH_LOOKUPS; i++)
    {
        found += lookup(i) ? 1 : 0;
    }
    if (found != hits)
    {
        char why[160];
        int at =
            snprintf(why, sizeof(why), "found %d of the %d devices it should; missed", found, hits);
        for (int i = 0; i < hits && at > 0 && at < (int)sizeof(why); i++)
        {
            if (!lookup(i))
            {
                at += snprintf(why + at, sizeof(why) - (size_t)at, " %04x:%04x",
                               benchDevices[i].vendor, benchDevices[i].product);
            }
        }
        (void)Fail(bench, why);
        return;
    }
    // Rounds of every device, as many as take about 0.2 s; the best of
    // RUNS.
    int rounds = 1;
    for (;;)
    {
        uint64_t start = Now();
        for (int round = 0; round < rounds; round++)
        {
            for (int i = 0; i < BENCH_LOOKUPS; i++)
            {
                found += lookup(i) ? 1 : 0;
            }
        }
        if (Now() - start > 200000000u)
        {
            break;
        }
        rounds *= 2;
    }
    double best = 1e30;
    for (int run = 0; run < RUNS; run++)
    {
        uint64_t start = Now();
        for (int round = 0; round < rounds; round++)
        {
            for (int i = 0; i < BENCH_LOOKUPS; i++)
            {
                found += lookup(i) ? 1 : 0;
            }
        }
        double each = (double)(Now() - start) / ((double)rounds * BENCH_LOOKUPS);
        best = each < best ? each : best;
    }
    // found keeps the lookups from being dropped as unused.
    printf("%-7s %-5s %10.3f us a lookup  (%d of %d known)%s\n", bench->name, bench->library,
           best / 1000.0, hits, BENCH_LOOKUPS, found < 0 ? " " : "");
    bench->phase = phaseDone;
}

int BenchEnd(Bench* bench, bool ok)
{
    InjectStop(&bench->injector);
    return ok && !bench->failed ? 0 : 1;
}
