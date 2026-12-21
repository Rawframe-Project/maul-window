// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The Win32 backend's input against Windows (a CI runner's desktop, or
// wine), driven through SendInput: keys with their codes, meanings and
// text, the keyboard layout's tag, Shift, a repeat, Alt and Caps Lock, a
// key sent without its scan code (Right Control, extended), Print
// Screen's release alone, text outside the BMP to its last character,
// a key and buttons handled late stamped with the time they were sent,
// a key whose own time is older than the one before it stamped no
// earlier, the pointer entering and moving, a double click, buttons held
// together and the mouse let go after them, a button whose capture is
// taken while it is held, the wheel, cursor shapes, a cursor made from
// images and its end, a hidden and confined cursor (its clip following
// the window and the focus), and a captured one with raw motion.

#include "test_harness.h"

#include "maul-window/event.h"
#include "maul-window/input.h"
#include "maul-window/native.h"

#include <string.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define DEADLINE_MS 10000u
// How long input waits before the backend handles it: the gap between
// sending and handling that the stamps are measured against.
#define LATE_MS     250u
#define MAX_RECORDS 256

// The keys by virtual key and scan code, as a keyboard sends them.
#define KEY_A     'A', 0x1E
#define KEY_SHIFT VK_LSHIFT, 0x2A
#define KEY_ALT   VK_LMENU, 0x38
#define KEY_CAPS  VK_CAPITAL, 0x3A

typedef enum Phase
{
    phaseCreate,
    phaseFocus,
    phaseKeys,
    phaseShift,
    phaseRepeat,
    phaseModifiers,
    phaseText,
    phaseLate,
    phasePointer,
    phaseClicks,
    phaseButtons,
    phaseHeld,
    phaseWheel,
    phaseShape,
    phaseImage,
    phaseShapeAgain,
    phaseImageAgain,
    phaseConfine,
    phaseRelease,
    phaseCapture,
    phaseRaw,
    phaseUncapture,
    phaseDone,
} Phase;

typedef struct Program
{
    Phase phase;
    ULONGLONG startMs;
    // When the late key was sent.
    uint64_t sentNs;
    mwinWindowId window;
    HWND hwnd;
    mwinEvent records[MAX_RECORDS];
    int count;
    char text[64];
    uint32_t textLength;
    bool entered;
    bool timedOut;
    mwinCursorId cursor;
} Program;

// Nanoseconds on the performance counter, the library's clock.
static uint64_t NowNs(void)
{
    LARGE_INTEGER counter;
    LARGE_INTEGER frequency;
    QueryPerformanceCounter(&counter);
    QueryPerformanceFrequency(&frequency);
    uint64_t seconds = (uint64_t)counter.QuadPart / (uint64_t)frequency.QuadPart;
    uint64_t rest = (uint64_t)counter.QuadPart % (uint64_t)frequency.QuadPart;
    return seconds * 1000000000u + rest * 1000000000u / (uint64_t)frequency.QuadPart;
}

static void Send(INPUT input)
{
    CHECK(SendInput(1, &input, sizeof(input)) == 1, "SendInput takes the input");
}

// A key with its own time in milliseconds on GetTickCount's clock, or
// 0 for the time it is sent.
static void KeyAt(WORD key, WORD scan, bool down, DWORD time)
{
    INPUT input = {.type = INPUT_KEYBOARD};
    input.ki.wVk = key;
    input.ki.wScan = scan;
    input.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
    input.ki.time = time;
    Send(input);
}

static void Key(WORD key, WORD scan, bool down)
{
    KeyAt(key, scan, down, 0);
}

static void Unit(WORD unit)
{
    INPUT input = {.type = INPUT_KEYBOARD};
    input.ki.wScan = unit;
    input.ki.dwFlags = KEYEVENTF_UNICODE;
    Send(input);
    input.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
    Send(input);
}

static void Mouse(DWORD flags, LONG dx, LONG dy, DWORD data)
{
    INPUT input = {.type = INPUT_MOUSE};
    input.mi.dx = dx;
    input.mi.dy = dy;
    input.mi.mouseData = data;
    input.mi.dwFlags = flags;
    Send(input);
}

static void Collect(Program* program, mwinContext* context)
{
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success && program->count < MAX_RECORDS)
    {
        if (event.kind == mwin_eventTextInput &&
            program->textLength + event.data.text.length <= sizeof(program->text))
        {
            memcpy(program->text + program->textLength, event.data.text.text,
                   event.data.text.length);
            program->textLength += event.data.text.length;
        }
        program->entered |= event.kind == mwin_eventCursorEntered;
        program->records[program->count++] = event;
    }
}

static const mwinEvent* Find(const Program* program, mwinEventKind type, int nth)
{
    for (int i = 0; i < program->count; i++)
    {
        if (program->records[i].kind == type && nth-- == 0)
        {
            return &program->records[i];
        }
    }
    return nullptr;
}

// The first record of a type for a key.
static const mwinEvent* KeyOf(const Program* program, mwinEventKind type, mwinKeyCode code)
{
    for (int i = 0; i < program->count; i++)
    {
        if (program->records[i].kind == type && program->records[i].data.key.code == code)
        {
            return &program->records[i];
        }
    }
    return nullptr;
}

typedef struct ButtonRecord
{
    mwinEventKind type;
    mwinMouseButton button;
    uint8_t held;
} ButtonRecord;

// Whether the phase's button records are these, in order.
static bool Buttons(const Program* program, const ButtonRecord* expected, int count)
{
    int seen = 0;
    bool same = true;
    for (int i = 0; i < program->count; i++)
    {
        const mwinEvent* event = &program->records[i];
        if (event->kind != mwin_eventButtonDown && event->kind != mwin_eventButtonUp)
        {
            continue;
        }
        same = same && seen < count && event->kind == expected[seen].type &&
               event->data.pointer.button == expected[seen].button &&
               event->data.pointer.buttons == expected[seen].held;
        seen += 1;
    }
    return same && seen == count;
}

static bool Ready(const Program* program)
{
    switch (program->phase)
    {
    case phaseCreate:
        return Find(program, mwin_eventShown, 0) != nullptr;
    case phaseFocus:
        return Find(program, mwin_eventRequestCompleted, 0) != nullptr;
    case phaseKeys:
    case phaseShift:
        return Find(program, mwin_eventKeyUp, program->phase == phaseShift ? 1 : 0) != nullptr;
    case phaseRepeat:
        return Find(program, mwin_eventKeyUp, 0) != nullptr;
    case phaseModifiers:
        return KeyOf(program, mwin_eventKeyUp, mwin_codePrintScreen) != nullptr;
    case phaseText:
        return program->textLength >= 8;
    case phaseLate:
        return Find(program, mwin_eventKeyUp, 1) != nullptr;
    case phasePointer:
        return Find(program, mwin_eventCursorMoved, 0) != nullptr;
    case phaseClicks:
        return Find(program, mwin_eventButtonUp, 1) != nullptr;
    case phaseButtons:
        return Find(program, mwin_eventButtonUp, 1) != nullptr;
    case phaseHeld:
        return Find(program, mwin_eventButtonDown, 0) != nullptr;
    case phaseWheel:
        return Find(program, mwin_eventWheel, 0) != nullptr;
    case phaseRaw:
        return Find(program, mwin_eventRawPointerDelta, 0) != nullptr;
    default:
        return Find(program, mwin_eventRequestCompleted, 0) != nullptr;
    }
}

// Whether the records' times never decrease.
static bool InOrder(const Program* program)
{
    for (int i = 1; i < program->count; i++)
    {
        if (program->records[i].timeNs < program->records[i - 1].timeNs)
        {
            return false;
        }
    }
    return true;
}

static bool TextIs(const Program* program, const char* text)
{
    return program->textLength == strlen(text) && memcmp(program->text, text, strlen(text)) == 0;
}

static RECT ClientOnScreen(HWND hwnd)
{
    RECT client;
    GetClientRect(hwnd, &client);
    MapWindowPoints(hwnd, nullptr, (POINT*)&client, 2);
    return client;
}

static bool ClipIs(RECT expected)
{
    RECT clip;
    return GetClipCursor(&clip) && EqualRect(&clip, &expected);
}

static RECT Desktop(void)
{
    int x = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    return (RECT){x, y, x + GetSystemMetrics(SM_CXVIRTUALSCREEN),
                  y + GetSystemMetrics(SM_CYVIRTUALSCREEN)};
}

static mwinOutcome Outcome(const Program* program)
{
    const mwinEvent* completed = Find(program, mwin_eventRequestCompleted, 0);
    return completed != nullptr ? completed->data.completion.outcome : 0;
}

// The pointer's phases.
static void AdvancePointer(Program* program)
{
    switch (program->phase)
    {
    case phasePointer:
    {
        const mwinEvent* moved = Find(program, mwin_eventCursorMoved, 0);
        CHECK(program->entered && moved->data.pointer.position.x == 100.0f &&
                  moved->data.pointer.position.y == 120.0f,
              "the pointer enters and moves in the window's units");
        for (int i = 0; i < 2; i++)
        {
            Mouse(MOUSEEVENTF_LEFTDOWN, 0, 0, 0);
            Mouse(MOUSEEVENTF_LEFTUP, 0, 0, 0);
        }
        break;
    }
    case phaseClicks:
    {
        static const ButtonRecord clicks[] = {{mwin_eventButtonDown, mwin_mouseButtonLeft, 0x01},
                                              {mwin_eventButtonUp, mwin_mouseButtonLeft, 0x00},
                                              {mwin_eventButtonDown, mwin_mouseButtonLeft, 0x01},
                                              {mwin_eventButtonUp, mwin_mouseButtonLeft, 0x00}};
        CHECK(Buttons(program, clicks, 4) &&
                  Find(program, mwin_eventButtonDown, 0)->data.pointer.clickCount == 1 &&
                  Find(program, mwin_eventButtonDown, 1)->data.pointer.clickCount == 2,
              "a quick second click is a double click");
        CHECK(GetCapture() == nullptr, "the mouse let go once the button is up");
        // Buttons that wait in the queue, as the late key.
        program->sentNs = NowNs();
        Mouse(MOUSEEVENTF_RIGHTDOWN, 0, 0, 0);
        Mouse(MOUSEEVENTF_XDOWN, 0, 0, XBUTTON2);
        Mouse(MOUSEEVENTF_XUP, 0, 0, XBUTTON2);
        Mouse(MOUSEEVENTF_RIGHTUP, 0, 0, 0);
        // hygiene: the scenario: buttons left waiting in the queue LATE_MS
        Sleep(LATE_MS);
        break;
    }
    case phaseButtons:
    {
        static const ButtonRecord held[] = {{mwin_eventButtonDown, mwin_mouseButtonRight, 0x02},
                                            {mwin_eventButtonDown, mwin_mouseButtonForward, 0x12},
                                            {mwin_eventButtonUp, mwin_mouseButtonForward, 0x02},
                                            {mwin_eventButtonUp, mwin_mouseButtonRight, 0x00}};
        CHECK(Buttons(program, held, 4), "buttons held together, each with the ones held");
        const mwinEvent* right = Find(program, mwin_eventButtonDown, 0);
        CHECK(right != nullptr && right->timeNs + 50000000u >= program->sentNs &&
                  right->timeNs < program->sentNs + (uint64_t)LATE_MS * 1000000u / 2u,
              "a button handled late carries the time it was sent");
        CHECK(GetCapture() == nullptr, "the mouse let go once both are up");
        Mouse(MOUSEEVENTF_RIGHTDOWN, 0, 0, 0);
        break;
    }
    case phaseHeld:
        // As another window or a menu takes the mouse; the release still
        // reaches the window here, before the wheel.
        CHECK(GetCapture() == program->hwnd && ReleaseCapture(), "the held mouse taken");
        Mouse(MOUSEEVENTF_RIGHTUP, 0, 0, 0);
        Mouse(MOUSEEVENTF_WHEEL, 0, 0, WHEEL_DELTA);
        break;
    case phaseWheel:
        CHECK(Find(program, mwin_eventInputStateReset, 0) != nullptr &&
                  Find(program, mwin_eventInputStateReset, 1) == nullptr &&
                  Find(program, mwin_eventButtonUp, 0) == nullptr,
              "a button whose capture is taken: one reset, and no release after it");
        CHECK(Find(program, mwin_eventWheel, 0)->data.wheel.y == 1.0f,
              "a detent away from the user");
        break;
    default:
        break;
    }
}

// A confined cursor's clip follows the window as it moves and resizes,
// lets go while another window has the focus, and comes back with it.
static void CheckConfinedFollows(const Program* program)
{
    RECT frame;
    GetWindowRect(program->hwnd, &frame);
    SetWindowPos(program->hwnd, nullptr, frame.left + 30, frame.top + 20, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER);
    CHECK(ClipIs(ClientOnScreen(program->hwnd)), "the clip follows the window as it moves");
    SetWindowPos(program->hwnd, nullptr, 0, 0, frame.right - frame.left - 40,
                 frame.bottom - frame.top - 30, SWP_NOMOVE | SWP_NOZORDER);
    CHECK(ClipIs(ClientOnScreen(program->hwnd)), "and as it resizes");
    HWND other = CreateWindowExW(0, L"STATIC", L"other", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0,
                                 200, 100, nullptr, nullptr, nullptr, nullptr);
    SetForegroundWindow(other);
    SetFocus(other);
    CHECK(GetFocus() == other && ClipIs(Desktop()), "let go while another window has the focus");
    SetForegroundWindow(program->hwnd);
    SetFocus(program->hwnd);
    CHECK(GetFocus() == program->hwnd && ClipIs(ClientOnScreen(program->hwnd)),
          "and clipped again with the focus back");
    DestroyWindow(other);
}

// The cursor's phases.
static void AdvanceCursor(Program* program, mwinContext* context)
{
    mwinOutcome outcome = Outcome(program);
    switch (program->phase)
    {
    case phaseWheel:
        CHECK(mwinWindow_RequestCursorShape(context, program->window, mwin_shapeText, nullptr) ==
                  mwin_success,
              "a text cursor");
        break;
    case phaseShape:
    {
        CHECK(outcome == mwin_outcomeDone && GetCursor() == LoadCursorA(nullptr, IDC_IBEAM),
              "the system's text cursor over the window");
        static uint8_t small[32 * 32 * 4];
        static uint8_t large[64 * 64 * 4];
        memset(small, 0xFF, sizeof(small));
        memset(large, 0xFF, sizeof(large));
        mwinIconImage images[2] = {{32, 32, 32 * 4, small}, {64, 64, 64 * 4, large}};
        mwinCursorDef def = mwinDefaultCursorDef();
        def.images = images;
        def.imageCount = 2;
        def.hotspotX = 4;
        def.hotspotY = 4;
        CHECK(mwinCreateCursor(context, &def, &program->cursor) == mwin_success &&
                  mwinWindow_RequestCursorImage(context, program->window, program->cursor,
                                                nullptr) == mwin_success,
              "a cursor made from images");
        break;
    }
    case phaseImage:
    case phaseImageAgain:
    {
        HCURSOR shown = GetCursor();
        CHECK(outcome == mwin_outcomeDone && shown != nullptr &&
                  shown != LoadCursorA(nullptr, IDC_IBEAM) &&
                  shown != LoadCursorA(nullptr, IDC_ARROW),
              "the cursor made from images over the window");
        if (program->phase == phaseImage)
        {
            CHECK(mwinWindow_RequestCursorShape(context, program->window, mwin_shapeText,
                                                nullptr) == mwin_success,
                  "a shape again");
            break;
        }
        CHECK(mwinDestroyCursor(context, program->cursor) == mwin_success &&
                  GetCursor() == LoadCursorA(nullptr, IDC_ARROW),
              "destroyed: the default shape");
        CHECK(mwinWindow_RequestCursorShape(context, program->window, mwin_shapeText, nullptr) ==
                      mwin_success &&
                  mwinWindow_RequestCursorMode(context, program->window, mwin_cursorConfinedHidden,
                                               nullptr) == mwin_success,
              "the text cursor again; confine and hide");
        break;
    }
    case phaseShapeAgain:
        CHECK(outcome == mwin_outcomeDone && GetCursor() == LoadCursorA(nullptr, IDC_IBEAM),
              "the shape in the image's place");
        CHECK(mwinWindow_RequestCursorImage(context, program->window, program->cursor, nullptr) ==
                  mwin_success,
              "the images again");
        break;
    case phaseConfine:
        CHECK(outcome == mwin_outcomeDone && GetCursor() == nullptr &&
                  ClipIs(ClientOnScreen(program->hwnd)),
              "confined: hidden and clipped to the client area");
        CheckConfinedFollows(program);
        CHECK(mwinWindow_RequestCursorMode(context, program->window, mwin_cursorVisible, nullptr) ==
                  mwin_success,
              "release");
        break;
    case phaseRelease:
        CHECK(outcome == mwin_outcomeDone && ClipIs(Desktop()) &&
                  GetCursor() == LoadCursorA(nullptr, IDC_IBEAM),
              "released: shown and free");
        CHECK(mwinWindow_RequestCursorMode(context, program->window, mwin_cursorCaptured,
                                           nullptr) == mwin_success,
              "capture");
        break;
    case phaseCapture:
    {
        RECT clip;
        CHECK(outcome == mwin_outcomeDone && GetClipCursor(&clip) && clip.right - clip.left == 1 &&
                  clip.bottom - clip.top == 1,
              "captured: held at one point");
        Mouse(MOUSEEVENTF_MOVE, 5, -3, 0);
        break;
    }
    case phaseRaw:
    {
        const mwinEvent* delta = Find(program, mwin_eventRawPointerDelta, 0);
        CHECK(delta->data.delta.x == 5.0f && delta->data.delta.y == -3.0f,
              "raw motion while captured");
        CHECK(mwinWindow_RequestCursorMode(context, program->window, mwin_cursorVisible, nullptr) ==
                  mwin_success,
              "release the capture");
        break;
    }
    case phaseUncapture:
        CHECK(outcome == mwin_outcomeDone && ClipIs(Desktop()), "released: free again");
        break;
    default:
        break;
    }
}

// The layout's language tag, its NUL left off, into a buffer of its
// length too.
static void CheckLayout(mwinContext* context)
{
    char tag[32];
    size_t length = 0;
    CHECK(mwinContext_GetKeyboardLayout(context, tag, sizeof(tag), &length) == mwin_success &&
              length >= 2 && memchr(tag, '\0', length) == nullptr,
          "the layout's language tag");
    char exact[32];
    size_t again = 0;
    CHECK(mwinContext_GetKeyboardLayout(context, exact, length, &again) == mwin_success &&
              again == length && memcmp(exact, tag, length) == 0,
          "and into a buffer of its length");
}

// The keyboard's phases.
static void AdvanceKeys(Program* program, mwinContext* context)
{
    const mwinEvent* down = Find(program, mwin_eventKeyDown, 0);
    switch (program->phase)
    {
    case phaseCreate:
        CHECK(mwinWindow_RequestFocus(context, program->window, nullptr) == mwin_success, "focus");
        break;
    case phaseFocus:
        Key(KEY_A, true);
        Key(KEY_A, false);
        break;
    case phaseKeys:
        CHECK(down != nullptr && down->data.key.code == mwin_codeKeyA &&
                  down->data.key.key == 'a' && !down->data.key.repeat && TextIs(program, "a"),
              "a key, what it means, and its text");
        CHECK(mwinContext_MapKeyCode(context, mwin_codeKeyA) == 'a' &&
                  mwinContext_MapKeyCode(context, mwin_codeEscape) ==
                      (MWIN_KEY_NAMED | mwin_codeEscape),
              "what keys mean in the layout");
        CheckLayout(context);
        Key(KEY_SHIFT, true);
        Key(KEY_A, true);
        Key(KEY_A, false);
        Key(KEY_SHIFT, false);
        break;
    case phaseShift:
    {
        const mwinEvent* a = Find(program, mwin_eventKeyDown, 1);
        CHECK(a != nullptr && a->data.key.code == mwin_codeKeyA && a->data.key.key == 'a' &&
                  (a->data.key.modifiers & mwin_modShift) != 0 && TextIs(program, "A"),
              "Shift changes the text, not the meaning");
        // Windows drops a second injected press of a held key, so the
        // keyboard's repeat is posted as it would come: bit 30 set.
        PostMessageW(program->hwnd, WM_KEYDOWN, 'A', 0x1E0001);
        PostMessageW(program->hwnd, WM_KEYDOWN, 'A', 0x401E0001);
        PostMessageW(program->hwnd, WM_KEYUP, 'A', (LPARAM)0xC01E0001u);
        break;
    }
    case phaseRepeat:
    {
        const mwinEvent* second = Find(program, mwin_eventKeyDown, 1);
        CHECK(second != nullptr && !down->data.key.repeat, "two presses, the first no repeat");
        CHECK(second != nullptr && second->data.key.repeat, "the second press a repeat");
        CHECK(TextIs(program, "aa"), "a repeat types again");
        Key(KEY_ALT, true);
        Key(KEY_A, true);
        Key(KEY_A, false);
        Key(KEY_ALT, false);
        // Caps Lock on for a key, then off again.
        Key(KEY_CAPS, true);
        Key(KEY_CAPS, false);
        Key(KEY_A, true);
        Key(KEY_A, false);
        Key(KEY_CAPS, true);
        Key(KEY_CAPS, false);
        // Without a scan code, as a program synthesizing keys sends them.
        PostMessageW(program->hwnd, WM_KEYDOWN, VK_RCONTROL, 1);
        PostMessageW(program->hwnd, WM_KEYUP, VK_RCONTROL, (LPARAM)0xC0000001u);
        // Print Screen as Windows sends it: its release alone.
        PostMessageW(program->hwnd, WM_KEYUP, VK_SNAPSHOT, (LPARAM)0xC1370001u);
        break;
    }
    case phaseModifiers:
    {
        const mwinEvent* alt = KeyOf(program, mwin_eventKeyDown, mwin_codeKeyA);
        CHECK(alt != nullptr && alt->data.key.code == mwin_codeKeyA &&
                  (alt->data.key.modifiers & mwin_modAlt) != 0,
              "Alt held with a key");
        bool caps = false;
        for (int i = 0; i < program->count; i++)
        {
            const mwinEvent* event = &program->records[i];
            caps |= event->kind == mwin_eventKeyDown && event->data.key.code == mwin_codeKeyA &&
                    (event->data.key.modifiers & mwin_modCapsLock) != 0;
        }
        CHECK(caps && (alt->data.key.modifiers & mwin_modCapsLock) == 0,
              "Caps Lock on for a key, and not before");
        CHECK(KeyOf(program, mwin_eventKeyDown, mwin_codeControlRight) != nullptr,
              "a key sent without its scan code: Right Control, extended");
        const mwinEvent* print = KeyOf(program, mwin_eventKeyDown, mwin_codePrintScreen);
        CHECK(print != nullptr && print < KeyOf(program, mwin_eventKeyUp, mwin_codePrintScreen),
              "Print Screen's release alone: pressed, then released");
        // U+1F600 and U+10FFFF, each in two UTF-16 units.
        Unit(0xD83D);
        Unit(0xDE00);
        Unit(0xDBFF);
        Unit(0xDFFF);
        break;
    }
    case phaseText:
        CHECK(TextIs(program, "\xF0\x9F\x98\x80\xF4\x8F\xBF\xBF") &&
                  Find(program, mwin_eventKeyDown, 0) == nullptr,
              "text outside the BMP to its last character, and no key for it");
        // A key that waits in the queue, as behind a long frame, then
        // one whose own time is older than the first's.
        program->sentNs = NowNs();
        Key(KEY_A, true);
        Key(KEY_A, false);
        KeyAt(KEY_A, true, GetTickCount() - 100u);
        KeyAt(KEY_A, false, GetTickCount() - 100u);
        // hygiene: the scenario: keys left waiting in the queue LATE_MS
        Sleep(LATE_MS);
        break;
    case phaseLate:
    {
        // The message's time is on GetTickCount's clock, in steps of 10
        // to 16 ms, so it may read a step before it was sent.
        CHECK(down != nullptr && down->timeNs + 50000000u >= program->sentNs &&
                  down->timeNs < program->sentNs + (uint64_t)LATE_MS * 1000000u / 2u,
              "a key handled late carries the time it was sent, not the time it was handled");
        const mwinEvent* up = Find(program, mwin_eventKeyUp, 0);
        const mwinEvent* older = Find(program, mwin_eventKeyDown, 1);
        CHECK(up != nullptr && older != nullptr && older->timeNs == up->timeNs,
              "a key whose own time is older is stamped no earlier than the one before");
        CHECK(InOrder(program), "every record's time no earlier than the one before");
        RECT client = ClientOnScreen(program->hwnd);
        float scale = (float)GetDpiForWindow(program->hwnd) / (float)USER_DEFAULT_SCREEN_DPI;
        SetCursorPos(client.left + (int)(100.0f * scale), client.top + (int)(120.0f * scale));
        break;
    }
    default:
        break;
    }
}

// What a phase brought, for a failure's report.
static void Dump(const Program* program)
{
    for (int i = 0; i < program->count; i++)
    {
        const mwinEvent* event = &program->records[i];
        if (event->kind == mwin_eventButtonDown || event->kind == mwin_eventButtonUp)
        {
            (void)printf("  phase %d: type %d, button %d, held %02x\n", (int)program->phase,
                         (int)event->kind, (int)event->data.pointer.button,
                         (unsigned)event->data.pointer.buttons);
            continue;
        }
        (void)printf("  phase %d: type %d, key %u, %s\n", (int)program->phase, (int)event->kind,
                     (unsigned)event->data.key.code, event->data.key.repeat ? "repeat" : "");
    }
}

static void Advance(Program* program, mwinContext* context)
{
    int failures = s_failures;
    if (program->phase == phaseCreate)
    {
        mwinNativeHandles handles;
        CHECK(mwinWindow_GetNativeHandles(context, program->window, &handles) == mwin_success,
              "the window's HWND");
        program->hwnd = handles.handles.win32.hwnd;
    }
    if (program->phase <= phaseLate)
    {
        AdvanceKeys(program, context);
    }
    else if (program->phase <= phaseButtons)
    {
        AdvancePointer(program);
    }
    else
    {
        AdvancePointer(program);
        AdvanceCursor(program, context);
    }
    if (s_failures != failures)
    {
        Dump(program);
    }
    program->phase += 1;
    program->count = 0;
    program->textLength = 0;
    program->startMs = GetTickCount64();
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    mwinWindowDef def = mwinDefaultWindowDef();
    def.size = (mwinSize){640.0f, 480.0f};
    program->startMs = GetTickCount64();
    return mwinCreateWindow(context, &def, &program->window, nullptr);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    Collect(program, context);
    if (Ready(program))
    {
        Advance(program, context);
    }
    else if (GetTickCount64() - program->startMs > DEADLINE_MS)
    {
        program->timedOut = true;
        return mwin_frameStop;
    }
    else
    {
        // hygiene: yields between frames; the wait ends on a report, within the deadline
        Sleep(1);
    }
    return program->phase == phaseDone ? mwin_frameStop : mwin_frameContinue;
}

int main(void)
{
    Program program = {0};
    // The pointer starts outside the window.
    SetCursorPos(0, 0);
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success, "the program runs on Windows");
    CHECK(!program.timedOut, "every phase completes in time");
    CHECK(program.phase == phaseDone, "every phase ran");
    if (program.timedOut)
    {
        (void)printf("timed out in phase %d\n", (int)program.phase);
    }
    return s_failures == 0 ? 0 : 1;
}
