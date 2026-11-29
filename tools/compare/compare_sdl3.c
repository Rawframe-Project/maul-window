// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// SDL3's harness (bench.h): the program's own loop, SDL_PollEvent
// drained, then the driver ticked. The video and gamepad subsystems are
// on, as a game's are, so SDL's pump reads its joysticks too.

#include "bench.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct Harness
{
    Bench* bench;
    SDL_Window* made;
    bool pad;
} Harness;

static SDL_Window* MakeWindow(void)
{
    return SDL_CreateWindow("compare", BENCH_WIDTH, BENCH_HEIGHT, 0);
}

static void Create(void* self)
{
    ((Harness*)self)->made = MakeWindow();
}

// SDL_CreateWindow returns once the window shows: on X11 it waits for
// the window's MapNotify, on Wayland for its first configure.
// SDL_SyncWindow would also wait out the time it gives a window manager,
// and the stand-in X server has none.
static bool Shown(void* self)
{
    return ((Harness*)self)->made != nullptr;
}

static void Destroy(void* self)
{
    Harness* harness = self;
    SDL_DestroyWindow(harness->made);
    harness->made = nullptr;
}

static bool PadFound(void* self)
{
    return ((Harness*)self)->pad;
}

// SDL's GUID of a device, as its Linux joystick code makes one: the bus,
// no CRC, the vendor, the product and the version, little-endian.
static SDL_GUID GuidOf(const BenchDevice* device)
{
    SDL_GUID guid = {0};
    uint16_t words[8] = {device->bus, 0, device->vendor, 0, device->product, 0, device->version, 0};
    for (int i = 0; i < 8; i++)
    {
        guid.data[2 * i] = (uint8_t)(words[i] & 0xFF);
        guid.data[2 * i + 1] = (uint8_t)(words[i] >> 8);
    }
    return guid;
}

static SDL_GUID s_guids[BENCH_LOOKUPS];

// What a program has to look a mapping up by GUID: SDL hands back a
// string of its own, which the program frees.
static bool Lookup(int index)
{
    char* mapping = SDL_GetGamepadMappingForGUID(s_guids[index]);
    SDL_free(mapping);
    return mapping != nullptr;
}

static int RunLookup(Bench* bench)
{
    if (!SDL_Init(SDL_INIT_GAMEPAD))
    {
        fprintf(stderr, "compare_sdl3: %s\n", SDL_GetError());
        return BenchEnd(bench, false);
    }
    for (int i = 0; i < BENCH_LOOKUPS; i++)
    {
        s_guids[i] = GuidOf(&benchDevices[i]);
    }
    BenchLookup(bench, Lookup, benchKnownDevices);
    SDL_Quit();
    return BenchEnd(bench, true);
}

int main(int argc, char** argv)
{
    Harness harness = {0};
    BenchRival rival = {Create, Shown, Destroy, PadFound, &harness};
    harness.bench = BenchStart(argc, argv, "sdl3", rival);
    if (harness.bench == nullptr)
    {
        return 1;
    }
    BenchCase which = BenchCaseOf(harness.bench);
    if (which == benchLookup)
    {
        return RunLookup(harness.bench);
    }
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD))
    {
        fprintf(stderr, "compare_sdl3: %s\n", SDL_GetError());
        return BenchEnd(harness.bench, false);
    }
    SDL_Window* window = which == benchCreate ? nullptr : MakeWindow();
    bool running = true;
    while (running)
    {
        int counted = 0;
        SDL_Event event;
        while (SDL_PollEvent(&event))
        {
            switch (event.type)
            {
            case SDL_EVENT_JOYSTICK_ADDED:
                harness.pad = SDL_OpenJoystick(event.jdevice.which) != nullptr || harness.pad;
                break;
            case SDL_EVENT_KEY_DOWN:
            case SDL_EVENT_KEY_UP:
                counted += which == benchKeys;
                break;
            case SDL_EVENT_MOUSE_MOTION:
                counted += which == benchMouse;
                break;
            case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
            case SDL_EVENT_JOYSTICK_BUTTON_UP:
                counted += which == benchPad;
                break;
            default:
                break;
            }
        }
        BenchCount(harness.bench, counted);
        running = BenchTick(harness.bench);
    }
    SDL_DestroyWindow(window);
    SDL_Quit();
    return BenchEnd(harness.bench, true);
}
