// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The injector (inject.h).

#include "inject.h"

#include "bench.h"

#include <fcntl.h>
#include <linux/uinput.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <xcb/xcb.h>
#include <xcb/xtest.h>

// The letter keys in the X server's usual keycodes (Q to P, A to L, Z
// to M), pressed in turn: a release and a press of the same key at the
// same server time are what X11 libraries read as the key repeating, so
// no key follows its own release.
static const uint8_t s_letters[] = {24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 38, 39, 40,
                                    41, 42, 43, 44, 45, 46, 52, 53, 54, 55, 56, 57, 58};

typedef struct Child
{
    xcb_connection_t* connection;
    xcb_window_t root;
    int pad;
    bool down;
    int step;
    size_t letter;
} Child;

// Waits for the X server to have handled every request sent.
static bool Sync(Child* child)
{
    xcb_get_input_focus_reply_t* reply = xcb_get_input_focus_reply(
        child->connection, xcb_get_input_focus(child->connection), nullptr);
    free(reply);
    return reply != nullptr;
}

static void Motion(Child* child, int x, int y)
{
    xcb_test_fake_input(child->connection, XCB_MOTION_NOTIFY, 0, XCB_CURRENT_TIME, child->root,
                        (int16_t)x, (int16_t)y, 0);
}

static bool Focus(Child* child)
{
    Motion(child, BENCH_WIDTH / 2, BENCH_HEIGHT / 2);
    xcb_query_pointer_reply_t* pointer = xcb_query_pointer_reply(
        child->connection, xcb_query_pointer(child->connection, child->root), nullptr);
    if (pointer == nullptr || pointer->child == XCB_NONE)
    {
        free(pointer);
        return false;
    }
    xcb_set_input_focus(child->connection, XCB_INPUT_FOCUS_POINTER_ROOT, pointer->child,
                        XCB_CURRENT_TIME);
    free(pointer);
    return Sync(child);
}

// GLFW takes a key's press at the same server time as its last press for
// an input method's copy, and drops it; a batch waits until the server's
// clock, in milliseconds, has moved on since the last.
static bool Keys(Child* child)
{
    (void)usleep(2000);
    for (int i = 0; i < BENCH_BATCH; i += 2)
    {
        uint8_t key = s_letters[child->letter];
        child->letter = (child->letter + 1) % sizeof(s_letters);
        xcb_test_fake_input(child->connection, XCB_KEY_PRESS, key, XCB_CURRENT_TIME, XCB_NONE, 0, 0,
                            0);
        xcb_test_fake_input(child->connection, XCB_KEY_RELEASE, key, XCB_CURRENT_TIME, XCB_NONE, 0,
                            0, 0);
    }
    return Sync(child);
}

// Motions back and forth across a few pixels about the middle, so that
// every one moves the pointer.
static bool Mouse(Child* child)
{
    for (int i = 0; i < BENCH_BATCH; i++)
    {
        child->step = (child->step + 1) % 8;
        Motion(child, BENCH_WIDTH / 2 + child->step, BENCH_HEIGHT / 2 + child->step);
    }
    return Sync(child);
}

static bool Write(int fd, uint16_t type, uint16_t code, int32_t value)
{
    struct input_event event = {.type = type, .code = code, .value = value};
    return write(fd, &event, sizeof(event)) == (ssize_t)sizeof(event);
}

// A joystick no database knows, so that every library reports it raw:
// its buttons from BTN_TRIGGER up and two axes.
static bool MakePad(Child* child)
{
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
    {
        return false;
    }
    bool made = ioctl(fd, UI_SET_EVBIT, EV_KEY) == 0 && ioctl(fd, UI_SET_EVBIT, EV_ABS) == 0;
    for (int i = 0; made && i < BENCH_PAD_BUTTONS; i++)
    {
        made = ioctl(fd, UI_SET_KEYBIT, BTN_TRIGGER + i) == 0;
    }
    struct uinput_abs_setup axes[2] = {
        {.code = ABS_X, .absinfo = {.minimum = -32768, .maximum = 32767}},
        {.code = ABS_Y, .absinfo = {.minimum = -32768, .maximum = 32767}},
    };
    for (int i = 0; made && i < 2; i++)
    {
        made =
            ioctl(fd, UI_SET_ABSBIT, axes[i].code) == 0 && ioctl(fd, UI_ABS_SETUP, &axes[i]) == 0;
    }
    struct uinput_setup setup = {.id = {.bustype = BUS_USB, .vendor = 0xF00D, .product = 0x0001},
                                 .name = "Maul compare stick"};
    made = made && ioctl(fd, UI_DEV_SETUP, &setup) == 0 && ioctl(fd, UI_DEV_CREATE) == 0;
    if (!made)
    {
        close(fd);
        return false;
    }
    child->pad = fd;
    return true;
}

// Every button down, or every button up, in one report.
static bool Pad(Child* child)
{
    if (child->pad < 0)
    {
        return false;
    }
    child->down = !child->down;
    bool written = true;
    for (int i = 0; written && i < BENCH_PAD_BUTTONS; i++)
    {
        written = Write(child->pad, EV_KEY, (uint16_t)(BTN_TRIGGER + i), child->down ? 1 : 0);
    }
    return written && Write(child->pad, EV_SYN, SYN_REPORT, 0);
}

static int Serve(int in, int out)
{
    Child child = {.pad = -1};
    child.connection = xcb_connect(nullptr, nullptr);
    if (xcb_connection_has_error(child.connection) != 0)
    {
        return 1;
    }
    child.root = xcb_setup_roots_iterator(xcb_get_setup(child.connection)).data->root;
    char command;
    while (read(in, &command, 1) == 1)
    {
        bool done = false;
        switch (command)
        {
        case injectFocus:
            done = Focus(&child);
            break;
        case injectKeys:
            done = Keys(&child);
            break;
        case injectMouse:
            done = Mouse(&child);
            break;
        case injectMakePad:
            done = MakePad(&child);
            break;
        case injectPad:
            done = Pad(&child);
            break;
        default:
            break;
        }
        char answer = done ? 'd' : 'x';
        if (write(out, &answer, 1) != 1)
        {
            break;
        }
    }
    if (child.pad >= 0)
    {
        (void)ioctl(child.pad, UI_DEV_DESTROY);
        close(child.pad);
    }
    xcb_disconnect(child.connection);
    return 0;
}

bool InjectStart(Injector* injector, bool pad)
{
    if (pad && access("/dev/uinput", W_OK) != 0)
    {
        return false;
    }
    int to[2];
    int from[2];
    if (pipe(to) != 0 || pipe(from) != 0)
    {
        return false;
    }
    int pid = fork();
    if (pid < 0)
    {
        return false;
    }
    if (pid == 0)
    {
        close(to[1]);
        close(from[0]);
        _exit(Serve(to[0], from[1]));
    }
    close(to[0]);
    close(from[1]);
    *injector = (Injector){.pid = pid, .to = to[1], .from = from[0]};
    return true;
}

bool Inject(Injector* injector, InjectCommand command)
{
    char sent = (char)command;
    char answer = 0;
    return write(injector->to, &sent, 1) == 1 && read(injector->from, &answer, 1) == 1 &&
           answer == 'd';
}

void InjectStop(Injector* injector)
{
    if (injector->pid <= 0)
    {
        return;
    }
    close(injector->to);
    close(injector->from);
    int status;
    (void)waitpid(injector->pid, &status, 0);
    *injector = (Injector){0};
}
