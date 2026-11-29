// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// GLFW's harness (bench.h): the program's own loop, glfwPollEvents with
// its callbacks counting, then the driver ticked. Windows have no
// graphics context (GLFW_NO_API), as Maul Window's and SDL's have none.
// GLFW reads a joystick when the program asks for its state, so the pad
// case asks once a frame; GLFW has no lookup of a mapping by device, so
// the lookup case is refused.

#include "bench.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Harness
{
    Bench* bench;
    GLFWwindow* made;
    int counted;
    unsigned char buttons[BENCH_PAD_BUTTONS];
} Harness;

static Harness s_harness;

static GLFWwindow* MakeWindow(void)
{
    return glfwCreateWindow(BENCH_WIDTH, BENCH_HEIGHT, "compare", nullptr, nullptr);
}

// glfwCreateWindow returns once the window system shows the window.
static void Create(void* self)
{
    ((Harness*)self)->made = MakeWindow();
}

static bool Shown(void* self)
{
    return ((Harness*)self)->made != nullptr;
}

static void Destroy(void* self)
{
    Harness* harness = self;
    glfwDestroyWindow(harness->made);
    harness->made = nullptr;
}

static bool PadFound(void* self)
{
    (void)self;
    return glfwJoystickPresent(GLFW_JOYSTICK_1) == GLFW_TRUE;
}

static void OnKey(GLFWwindow* window, int key, int scancode, int action, int mods)
{
    (void)window;
    (void)key;
    (void)scancode;
    (void)mods;
    s_harness.counted += BenchCaseOf(s_harness.bench) == benchKeys && action != GLFW_REPEAT;
}

static void OnCursor(GLFWwindow* window, double x, double y)
{
    (void)window;
    (void)x;
    (void)y;
    s_harness.counted += BenchCaseOf(s_harness.bench) == benchMouse;
}

// The joystick's buttons read, each change counted.
static void ReadPad(Harness* harness)
{
    int count = 0;
    const unsigned char* buttons = glfwGetJoystickButtons(GLFW_JOYSTICK_1, &count);
    for (int i = 0; buttons != nullptr && i < count && i < BENCH_PAD_BUTTONS; i++)
    {
        harness->counted += buttons[i] != harness->buttons[i];
        harness->buttons[i] = buttons[i];
    }
}

static int Platform(void)
{
    const char* platform = getenv("COMPARE_PLATFORM");
    return platform != nullptr && strcmp(platform, "wayland") == 0 ? GLFW_PLATFORM_WAYLAND
                                                                   : GLFW_PLATFORM_X11;
}

int main(int argc, char** argv)
{
    Harness* harness = &s_harness;
    BenchRival rival = {Create, Shown, Destroy, PadFound, harness};
    harness->bench = BenchStart(argc, argv, "glfw", rival);
    if (harness->bench == nullptr)
    {
        return 1;
    }
    BenchCase which = BenchCaseOf(harness->bench);
    if (which == benchLookup)
    {
        printf("%-7s %-5s refused: GLFW looks a mapping up only for a connected joystick\n",
               "lookup", "glfw");
        return BenchEnd(harness->bench, true);
    }
    glfwInitHint(GLFW_PLATFORM, Platform());
    if (glfwInit() != GLFW_TRUE)
    {
        return BenchEnd(harness->bench, false);
    }
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    GLFWwindow* window = nullptr;
    if (which != benchCreate)
    {
        window = MakeWindow();
        glfwSetKeyCallback(window, OnKey);
        glfwSetCursorPosCallback(window, OnCursor);
    }
    // Joysticks start with the first call that asks of them.
    (void)glfwJoystickPresent(GLFW_JOYSTICK_1);
    bool running = true;
    while (running)
    {
        harness->counted = 0;
        glfwPollEvents();
        if (which == benchPad)
        {
            ReadPad(harness);
        }
        BenchCount(harness->bench, harness->counted);
        running = BenchTick(harness->bench);
    }
    if (window != nullptr)
    {
        glfwDestroyWindow(window);
    }
    glfwTerminate();
    return BenchEnd(harness->bench, true);
}
