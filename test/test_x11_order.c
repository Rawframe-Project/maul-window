// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Requests in any order (any_order.h) of two X11 windows, against the window
// manager of x11_manager.h, which is late in any way: what was asked last
// is what holds, by the window manager's reading and the windows' state.
// Skipped (exit status 77) without Xvfb.

#include "any_order.h"
#include "test_harness.h"
#include "x11_manager.h"

static void BeginRound(Order* order, const Round* round)
{
    Manager* manager = order->user;
    manager->mapsFirst = (round->way & 1) != 0;
    manager->mapsLater = (round->way & 2) != 0;
    manager->movesLast = (round->way & 4) != 0;
    // Nothing of the round before is left.
    manager->focused = 0;
    manager->leaving = 0;
    memset(manager->kept, 0, sizeof(manager->kept));
    manager->keptNext = 0;
}

static int Serve(Order* order, int most)
{
    Manager* manager = order->user;
    int did = ManageSome(manager, most);
    // What it did has reached the X server, and the backend.
    free(xcb_get_input_focus_reply(manager->connection, xcb_get_input_focus(manager->connection),
                                   nullptr));
    return did;
}

// Whether the window manager does nothing for longer than one is given, half
// a second: then what is asked may be denied, or lost on it. What holds is
// that state and window manager agree, and that none fills the screen.
static bool IsLate(const Round* round)
{
    bool late = false;
    for (int i = 0; i < round->count; i++)
    {
        late = late || (round->steps[i].pauseMs > 400 && round->steps[i].turn != ORDER_ALL);
    }
    return late;
}

static const char* WrongPlace(Manager* manager, const Wanted* wanted, xcb_window_t window,
                              const mwinWindowState* state, bool late)
{
    if (state->mode == mwin_modeWindowed && state->size.width >= (float)SCREEN_WIDTH)
    {
        return "a windowed window fills the screen";
    }
    if (late || !wanted->plain)
    {
        // What a window manager makes of a place or size asked for in
        // another mode is its own to say.
        return nullptr;
    }
    mwinSize size = wanted->size >= 0 ? s_sizes[wanted->size] : s_madeSize;
    const uint32_t sides[2] = {(uint32_t)size.width, (uint32_t)size.height};
    if (!HasOwn(manager, window, nullptr, sides) || state->size.width != size.width ||
        state->size.height != size.height)
    {
        return "it has not the size asked for last";
    }
    if (wanted->place < 0)
    {
        return nullptr;
    }
    mwinPosition place = s_places[wanted->place];
    const uint32_t at[2] = {(uint32_t)place.x, (uint32_t)place.y};
    return HasOwn(manager, window, at, nullptr) && state->position.x == place.x &&
                   state->position.y == place.y
               ? nullptr
               : "it is not at the place asked for last";
}

static const char* Wrong(Order* order, mwinContext* context, int index)
{
    Manager* manager = order->user;
    const Wanted* wanted = &order->wanted[index];
    bool late = IsLate(&order->round);
    mwinWindowState state = {0};
    if (mwinWindow_GetState(context, order->windows[index], &state) != mwin_success ||
        !state.created)
    {
        return "it is not made";
    }
    xcb_window_t window = Handle(context, order->windows[index]);
    if (state.style != wanted->style)
    {
        return "its state has not the style asked for last";
    }
    if (!late && !wanted->anyMode && state.mode != wanted->mode)
    {
        return "its state has not the mode asked for last";
    }
    if (state.visible != (wanted->visible && state.mode != mwin_modeMinimized))
    {
        return wanted->visible ? "its state says hidden" : "its state says visible";
    }
    if (!wanted->visible)
    {
        return StateOf(manager, window) == stateWithdrawn && !Mapped(manager, window)
                   ? nullptr
                   : "it is not hidden";
    }
    if (!Given(manager, window, state.mode))
    {
        return "the window manager has it in another mode than its state";
    }
    if (Mapped(manager, window) != (state.mode != mwin_modeMinimized))
    {
        return "it is not mapped as its mode wants";
    }
    if (!late && Has(manager, window, atomAbove) != ((wanted->style & mwin_styleAlwaysOnTop) != 0))
    {
        return "it is not above as asked last";
    }
    if (!late && wanted->focused && manager->focused != window)
    {
        return "it was given no keyboard";
    }
    return WrongPlace(manager, wanted, window, &state, late);
}

static void Tell(Order* order, mwinContext* context, int index)
{
    const Manager* manager = order->user;
    const Wanted* wanted = &order->wanted[index];
    mwinWindowState state = {0};
    (void)!mwinWindow_GetState(context, order->windows[index], &state);
    xcb_window_t window = Handle(context, order->windows[index]);
    (void)printf("  %c: wanted visible %d, %s%s; its state: created %d, visible %d, %s, at %d %d, "
                 "%d by %d; the window manager: state %u, mapped %d, maximized %d, fullscreen %d, "
                 "hidden %d, above %d, the keyboard %d\n",
                 'A' + index, wanted->visible, s_modeNames[wanted->mode],
                 wanted->anyMode ? " or before" : "", state.created, state.visible,
                 s_modeNames[state.mode], (int)state.position.x, (int)state.position.y,
                 (int)state.size.width, (int)state.size.height, (unsigned)StateOf(manager, window),
                 Mapped(manager, window), Has(manager, window, atomVertical),
                 Has(manager, window, atomFullscreen), Has(manager, window, atomHidden),
                 Has(manager, window, atomAbove), manager->focused == window);
}

// The user has the window manager give a window a mode, one it holds.
static bool GiveMode(Order* order, mwinContext* context, int index, mwinWindowMode mode)
{
    Manager* manager = order->user;
    xcb_window_t window = Handle(context, order->windows[index]);
    if (window == 0 || window == manager->taken || StateOf(manager, window) == stateWithdrawn)
    {
        return false;
    }
    if (mode == mwin_modeMinimized)
    {
        if (StateOf(manager, window) != stateIconic)
        {
            Iconify(manager, window);
        }
    }
    else
    {
        bool full = Has(manager, window, atomFullscreen);
        Change(manager, window, manager->atoms[atomFullscreen],
               mode == mwin_modeBorderlessFullscreen);
        Change(manager, window, manager->atoms[atomVertical], mode == mwin_modeMaximized);
        Change(manager, window, manager->atoms[atomHorizontal], mode == mwin_modeMaximized);
        if (full != (mode == mwin_modeBorderlessFullscreen))
        {
            Fill(manager, window, !full);
        }
        if (StateOf(manager, window) == stateIconic)
        {
            BringBack(manager, window);
        }
    }
    xcb_flush(manager->connection);
    return true;
}

// This window manager does all it is asked, but may be later than one is
// given: then a request may be denied, and is carried out yet.
static bool Allows(Order* order, mwinContext* context, const Asked* asked, mwinOutcome outcome)
{
    (void)context;
    (void)asked;
    return IsLate(&order->round) && outcome == mwin_outcomeDenied;
}

int main(int argc, char** argv)
{
    static Manager manager;
    static Order order;
    static const OrderServer server = {BeginRound, Serve, Wrong, Tell, Allows, GiveMode, false};
    ManagerStart(&manager, 0, nullptr);
    order.server = &server;
    order.user = &manager;
    CHECK(RunOrder(&order, argc, argv), "requests in any order");
    ManagerStop(&manager);
    return s_failures == 0 ? 0 : 1;
}
