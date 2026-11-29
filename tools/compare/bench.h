// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The comparison harnesses' shared driver. Each harness (compare_maul,
// compare_sdl3, compare_glfw) is one library's program: it runs its
// library's loop and, once a frame, after the library has pumped the
// window system and the program has drained what it reported, calls
// BenchTick. The driver times the frames, drives the injector
// (inject.h) and prints one line of results.
//
//     compare_<library> frame | create | keys | mouse | pad | lookup
//
// - frame: one window shown and nothing happening, the time from one
//   frame to the next: the library's own cost a frame.
// - create: a window made, shown and destroyed, from the call to the
//   library's word that it shows.
// - keys, mouse, pad: a batch of key presses and releases, pointer
//   motions or raw gamepad button changes injected and waiting before a
//   frame; the frame after it, less a frame after nothing, a batch's
//   cost. Frames with a batch alternate with frames without one.
// - lookup: a gamepad's mapping found among the library's database, by
//   bus, vendor, product and version, with no window system.
//
// Results are medians over many samples on the host's monotonic clock;
// timings vary from run to run and are never a gate.

#ifndef MAUL_WINDOW_COMPARE_BENCH_H
#define MAUL_WINDOW_COMPARE_BENCH_H

#include <stdbool.h>
#include <stdint.h>

// The window every harness shows: as large as the stand-in X server's
// screen, so that its middle, where the injector points, is in it
// wherever the library places it.
#define BENCH_WIDTH  1280
#define BENCH_HEIGHT 1024

// Events of each batch, and the raw gamepad's buttons.
#define BENCH_BATCH       32
#define BENCH_PAD_BUTTONS 16

typedef enum BenchCase
{
    benchFrame,
    benchCreate,
    benchKeys,
    benchMouse,
    benchPad,
    benchLookup,
} BenchCase;

// What a harness does for the driver.
typedef struct BenchRival
{
    // The create case: start making a window, shown; whether it shows
    // yet; destroy it.
    void (*create)(void* self);
    bool (*shown)(void* self);
    void (*destroy)(void* self);
    // The pad case: whether the library has found the injector's pad.
    bool (*padFound)(void* self);
    void* self;
} BenchRival;

typedef struct Bench Bench;

// Reads the case from the command line and starts the injector where
// the case needs one; NULL on a bad command line, with the usage
// printed.
Bench* BenchStart(int argc, char** argv, const char* library, BenchRival rival);

BenchCase BenchCaseOf(const Bench* bench);

// Called once a frame, after the frame's events were drained: false once
// the case is done, its results printed.
bool BenchTick(Bench* bench);

// Counts events of the case's kind the library reported this frame.
void BenchCount(Bench* bench, int events);

// The lookup case: times lookup(index) over the indices, and prints the
// result. A lookup returns whether it found a mapping; hits says how
// many of BENCH_LOOKUPS the library should find.
#define BENCH_LOOKUPS 64
void BenchLookup(Bench* bench, bool (*lookup)(int index), int hits);

// The devices the lookup case looks up: the first hits are in every
// library's database, the rest in none.
typedef struct BenchDevice
{
    uint16_t bus;
    uint16_t vendor;
    uint16_t product;
    uint16_t version;
} BenchDevice;

extern const BenchDevice benchDevices[BENCH_LOOKUPS];
extern const int benchKnownDevices;

// Stops the injector; the exit status.
int BenchEnd(Bench* bench, bool ok);

#endif // MAUL_WINDOW_COMPARE_BENCH_H
