// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The Win32 backend's touch and pen against Windows, driven through
// touch injection and a synthetic pen: a touch down, moved and up with
// one id and its pressure; a touch Windows takes from the window while
// it is down (WM_POINTERCAPTURECHANGED, sent as Windows sends it),
// cancelled with its id and never lifted; and a pen hovering, its barrel
// button, down with pressure and tilt, and up; and a pen Windows takes
// while it is down with its barrel button held, its button let go and
// its tip lifted once; a pen lifted with its button held, which keeps it
// whatever becomes of the capture, until it hovers off the window; and
// one drawn off the window and lifted there. Where Windows injects neither (wine),
// the test is skipped (exit status 77). Injection now and then loses a
// gesture, the first after a window shows most of all, so a gesture
// that brings nothing is sent again.

#define _WIN32_WINNT  0x0A00
#define WINVER        0x0A00
#define NTDDI_VERSION 0x0A000006

#include "test_harness.h"

#include "maul-window/event.h"
#include "maul-window/native.h"

#define WIN32_LEAN_AND_MEAN
#include <string.h>
#include <windows.h>

#define DEADLINE_MS 10000u
#define RESEND_MS   1000u
#define SETTLE_MS   200u
#define MAX_RECORDS 64

// The synthetic pen, Windows 10 1809's, found at run time: mingw's
// import library lacks it and wine does not have it.
typedef HSYNTHETICPOINTERDEVICE(WINAPI* CreateFunction)(POINTER_INPUT_TYPE, ULONG,
                                                        POINTER_FEEDBACK_MODE);
typedef BOOL(WINAPI* InjectFunction)(HSYNTHETICPOINTERDEVICE, const POINTER_TYPE_INFO*, UINT32);
typedef void(WINAPI* DestroyFunction)(HSYNTHETICPOINTERDEVICE);

typedef enum Phase
{
    phaseCreate,
    phaseTouch,
    phaseCancelDown,
    phaseCancelled,
    phasePen,
    phasePenDown,
    phasePenTaken,
    phasePenLifted,
    phasePenLeft,
    phasePenDrawnOff,
    phaseDone,
} Phase;

typedef struct Program
{
    Phase phase;
    ULONGLONG startMs;
    ULONGLONG sentMs;
    mwinWindowId window;
    HWND hwnd;
    HSYNTHETICPOINTERDEVICE pen;
    // The touch that Windows then takes, by its pointer id, and whether
    // Windows took its lifting.
    uint64_t cancelled;
    bool lifted;
    InjectFunction inject;
    mwinEvent records[MAX_RECORDS];
    int count;
    bool timedOut;
} Program;

// The pointer messages the thread took, for a failure's report, and the
// pointer id of the last pen to go down, 0 for none.
static int s_pointerMessages = 0;
static UINT32 s_penPointer = 0;

static LRESULT CALLBACK OnMessage(int code, WPARAM wParam, LPARAM lParam)
{
    const MSG* message = (const MSG*)lParam;
    if (code == HC_ACTION && wParam == PM_REMOVE && message->message >= WM_NCPOINTERUPDATE &&
        message->message <= WM_POINTERROUTEDRELEASED)
    {
        s_pointerMessages += 1;
        POINTER_INPUT_TYPE type = PT_POINTER;
        UINT32 id = GET_POINTERID_WPARAM(message->wParam);
        if (message->message == WM_POINTERDOWN && GetPointerType(id, &type) && type == PT_PEN)
        {
            s_penPointer = id;
        }
        (void)printf("    message 0x%x, pointer %u\n", message->message,
                     (unsigned)GET_POINTERID_WPARAM(message->wParam));
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

// A point of the client area, in pixels from its top left, on screen.
static POINT OnScreen(const Program* program, LONG x, LONG y)
{
    POINT point = {x, y};
    ClientToScreen(program->hwnd, &point);
    return point;
}

// What a gesture brought, for a failure's report.
static void Dump(const Program* program)
{
    POINT point = OnScreen(program, 100, 80);
    (void)printf("  phase %d: %d records, %d pointer messages; under the point %p, the window "
                 "%p, foreground %p; the cancelled touch's lift taken %d\n",
                 (int)program->phase, program->count, s_pointerMessages,
                 (void*)WindowFromPoint(point), (void*)program->hwnd, (void*)GetForegroundWindow(),
                 (int)program->lifted);
    for (int i = 0; i < program->count; i++)
    {
        (void)printf("    record %d\n", (int)program->records[i].kind);
    }
}

static void Collect(Program* program, mwinContext* context)
{
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success && program->count < MAX_RECORDS)
    {
        program->records[program->count++] = event;
    }
}

static const mwinEvent* Find(const Program* program, mwinEventKind type)
{
    for (int i = 0; i < program->count; i++)
    {
        if (program->records[i].kind == type)
        {
            return &program->records[i];
        }
    }
    return nullptr;
}

static int Count(const Program* program, mwinEventKind type)
{
    int count = 0;
    for (int i = 0; i < program->count; i++)
    {
        count += program->records[i].kind == type ? 1 : 0;
    }
    return count;
}

// Whether a position in logical units is a pixel of the client area.
static bool At(const Program* program, mwinPosition position, float x, float y)
{
    float scale = (float)GetDpiForWindow(program->hwnd) / (float)USER_DEFAULT_SCREEN_DPI;
    return position.x * scale > x - 1.0f && position.x * scale < x + 1.0f &&
           position.y * scale > y - 1.0f && position.y * scale < y + 1.0f;
}

// Whether Windows took the contact.
static bool Touch(const Program* program, LONG x, LONG y, POINTER_FLAGS flags)
{
    POINTER_TOUCH_INFO contact = {0};
    contact.pointerInfo.pointerType = PT_TOUCH;
    contact.pointerInfo.ptPixelLocation = OnScreen(program, x, y);
    contact.pointerInfo.pointerFlags = flags;
    contact.touchMask = TOUCH_MASK_CONTACTAREA | TOUCH_MASK_ORIENTATION | TOUCH_MASK_PRESSURE;
    POINT at = contact.pointerInfo.ptPixelLocation;
    contact.rcContact = (RECT){at.x - 2, at.y - 2, at.x + 2, at.y + 2};
    contact.orientation = 90;
    contact.pressure = 512;
    bool taken = InjectTouchInput(1, &contact) != 0;
    if (!taken)
    {
        (void)printf("  touch not taken: error %lu\n", GetLastError());
    }
    // A frame apart, as a digitizer reports.
    // hygiene: injected contacts a frame apart, as a digitizer reports
    Sleep(16);
    return taken;
}

// Whether Windows took the pen's report.
static bool Pen(const Program* program, LONG x, LONG y, POINTER_FLAGS flags, PEN_FLAGS pen)
{
    POINTER_TYPE_INFO info = {.type = PT_PEN};
    info.penInfo.pointerInfo.pointerType = PT_PEN;
    info.penInfo.pointerInfo.ptPixelLocation = OnScreen(program, x, y);
    info.penInfo.pointerInfo.pointerFlags = flags;
    info.penInfo.penFlags = pen;
    info.penInfo.penMask = PEN_MASK_PRESSURE | PEN_MASK_TILT_X | PEN_MASK_TILT_Y;
    info.penInfo.pressure = (flags & POINTER_FLAG_INCONTACT) != 0 ? 256 : 0;
    info.penInfo.tiltX = 30;
    info.penInfo.tiltY = -15;
    bool taken = program->inject(program->pen, &info, 1) != 0;
    if (!taken)
    {
        (void)printf("  pen not taken: error %lu\n", GetLastError());
    }
    // hygiene: injected contacts a frame apart, as a digitizer reports
    Sleep(16);
    return taken;
}

// A place of the screen off the window, from the client area's top left:
// the window is at the screen's top left corner, and smaller than it.
static POINT OffWindow(const Program* program)
{
    POINT point = {GetSystemMetrics(SM_CXSCREEN) - 8, 150};
    ScreenToClient(program->hwnd, &point);
    return point;
}

// The pen hovering with its barrel button held, then down.
static bool PenDown(const Program* program)
{
    const POINTER_FLAGS contact = POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT;
    const POINTER_FLAGS hover = POINTER_FLAG_INRANGE | POINTER_FLAG_UPDATE;
    bool hovered = Pen(program, 200, 150, hover, PEN_FLAG_BARREL);
    return Pen(program, 200, 150, POINTER_FLAG_DOWN | contact, PEN_FLAG_BARREL) && hovered;
}

// The pen lifted with its button let go, then out of range.
static void PenUp(const Program* program)
{
    (void)Pen(program, 200, 150, POINTER_FLAG_UP | POINTER_FLAG_INRANGE, PEN_FLAG_NONE);
    (void)Pen(program, 200, 150, POINTER_FLAG_UPDATE, PEN_FLAG_NONE);
}

// A touch down, moved and lifted; a pen hovering with its barrel button
// held, down, and lifted with it let go; the pen down again, then taken.
static void SendGesture(Program* program)
{
    const POINTER_FLAGS contact = POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT;
    const POINTER_FLAGS hover = POINTER_FLAG_INRANGE | POINTER_FLAG_UPDATE;
    const POINT off = OffWindow(program);
    program->count = 0;
    program->sentMs = GetTickCount64();
    if (program->phase == phaseTouch)
    {
        Touch(program, 100, 80, POINTER_FLAG_DOWN | contact);
        Touch(program, 120, 90, POINTER_FLAG_UPDATE | contact);
        Touch(program, 120, 90, POINTER_FLAG_UP);
    }
    else if (program->phase == phaseCancelDown)
    {
        Touch(program, 100, 80, POINTER_FLAG_DOWN | contact);
    }
    else if (program->phase == phaseCancelled)
    {
        // Windows takes the touch from the window, as it does for a
        // gesture of the system's: the message it sends then, while the
        // touch is still down. Its lifting no longer reaches the window.
        Touch(program, 100, 80, POINTER_FLAG_UPDATE | contact);
        SendMessageW(program->hwnd, WM_POINTERCAPTURECHANGED,
                     MAKEWPARAM((WORD)program->cancelled, 0), 0);
        program->lifted = Touch(program, 100, 80, POINTER_FLAG_UP);
    }
    else if (program->phase == phasePen)
    {
        (void)PenDown(program);
        PenUp(program);
    }
    else if (program->phase == phasePenDown)
    {
        s_penPointer = 0;
        (void)PenDown(program);
    }
    else if (program->phase == phasePenLifted)
    {
        // Lifted with its button held, still over the window, with the
        // message that would end its capture.
        (void)PenDown(program);
        (void)Pen(program, 200, 150, POINTER_FLAG_UP | POINTER_FLAG_INRANGE, PEN_FLAG_BARREL);
        SendMessageW(program->hwnd, WM_POINTERCAPTURECHANGED, MAKEWPARAM((WORD)s_penPointer, 0), 0);
        (void)Pen(program, 200, 150, hover, PEN_FLAG_BARREL);
    }
    else if (program->phase == phasePenLeft)
    {
        (void)Pen(program, 200, 150, hover, PEN_FLAG_BARREL);
        (void)Pen(program, off.x, off.y, hover, PEN_FLAG_BARREL);
    }
    else if (program->phase == phasePenDrawnOff)
    {
        (void)PenDown(program);
        (void)Pen(program, off.x, off.y, POINTER_FLAG_UPDATE | contact, PEN_FLAG_BARREL);
        (void)Pen(program, off.x, off.y, POINTER_FLAG_UP | POINTER_FLAG_INRANGE, PEN_FLAG_BARREL);
        (void)Pen(program, off.x, off.y, hover, PEN_FLAG_BARREL);
    }
    else
    {
        // Windows takes the pen from the window while it is down with its
        // button held: the message it sends then. The pen is lifted only
        // once that is read, so that only the backend can lift it before.
        SendMessageW(program->hwnd, WM_POINTERCAPTURECHANGED, MAKEWPARAM((WORD)s_penPointer, 0), 0);
    }
}

static bool Ready(const Program* program)
{
    switch (program->phase)
    {
    case phaseCreate:
        return Find(program, mwin_eventShown) != nullptr;
    case phaseTouch:
        return Find(program, mwin_eventTouchUp) != nullptr ||
               Find(program, mwin_eventTouchCancelled) != nullptr;
    case phaseCancelDown:
        return Find(program, mwin_eventTouchDown) != nullptr;
    case phaseCancelled:
        // Long enough for the lifting to arrive, were it posted.
        return Find(program, mwin_eventTouchCancelled) != nullptr &&
               GetTickCount64() - program->sentMs > SETTLE_MS;
    case phasePenDown:
        return Find(program, mwin_eventPenDown) != nullptr && s_penPointer != 0;
    case phasePenTaken:
        // Long enough for every record of the message to be read; the
        // pen stays down in Windows until then.
        return GetTickCount64() - program->sentMs > SETTLE_MS;
    case phasePenLifted:
    case phasePenDrawnOff:
        // Long enough for a release or a second one to arrive.
        return Find(program, mwin_eventPenUp) != nullptr &&
               GetTickCount64() - program->sentMs > SETTLE_MS;
    case phasePenLeft:
        return Find(program, mwin_eventPenButtonUp) != nullptr;
    default:
        return Find(program, mwin_eventPenUp) != nullptr;
    }
}

static void CheckTouch(const Program* program)
{
    const mwinEvent* down = Find(program, mwin_eventTouchDown);
    const mwinEvent* moved = Find(program, mwin_eventTouchMoved);
    const mwinEvent* up = Find(program, mwin_eventTouchUp);
    CHECK(down != nullptr && At(program, down->data.touch.position, 100.0f, 80.0f) &&
              down->data.touch.pressure == 0.5f,
          "a touch down where it lands, with its pressure");
    CHECK(down != nullptr && moved != nullptr && moved->data.touch.id == down->data.touch.id &&
              At(program, moved->data.touch.position, 120.0f, 90.0f),
          "the touch moves, the same id");
    CHECK(down != nullptr && up != nullptr && up->data.touch.id == down->data.touch.id,
          "the touch lifts, the same id");
    CHECK(Find(program, mwin_eventButtonDown) == nullptr, "no mouse made of the touch");
}

static void CheckPen(const Program* program)
{
    const mwinEvent* pressed = Find(program, mwin_eventPenButtonDown);
    const mwinEvent* down = Find(program, mwin_eventPenDown);
    const mwinEvent* up = Find(program, mwin_eventPenUp);
    CHECK(pressed != nullptr && pressed->data.pen.button == mwin_penButtonBarrel &&
              (pressed->data.pen.flags & mwin_penContact) == 0 &&
              At(program, pressed->data.pen.position, 200.0f, 150.0f),
          "the barrel button, the pen hovering");
    CHECK(down != nullptr && down->data.pen.pressure == 0.25f && down->data.pen.tiltX == 30.0f &&
              down->data.pen.tiltY == -15.0f &&
              down->data.pen.flags == (mwin_penContact | mwin_penBarrel),
          "the pen down with its pressure and tilt");
    CHECK(Find(program, mwin_eventPenButtonUp) != nullptr &&
              (up->data.pen.flags & mwin_penContact) == 0,
          "the pen up, its button let go");
    CHECK(Find(program, mwin_eventButtonDown) == nullptr, "no mouse made of the pen");
}

static void CheckPenTaken(const Program* program)
{
    const mwinEvent* released = Find(program, mwin_eventPenButtonUp);
    const mwinEvent* up = Find(program, mwin_eventPenUp);
    CHECK(released != nullptr && released->data.pen.button == mwin_penButtonBarrel &&
              released->data.pen.flags == mwin_penContact,
          "a pen Windows takes: its barrel button let go, the tip still down");
    CHECK(up != nullptr && released != nullptr && released < up && up->data.pen.flags == 0 &&
              At(program, up->data.pen.position, 200.0f, 150.0f),
          "then its tip lifted where it was");
    CHECK(Count(program, mwin_eventPenUp) == 1 && Count(program, mwin_eventPenButtonUp) == 1,
          "the pen lifted and its button let go once");
}

static void CheckPenDrawnOff(const Program* program)
{
    const mwinEvent* up = Find(program, mwin_eventPenUp);
    CHECK(Count(program, mwin_eventPenDown) == 1 && Count(program, mwin_eventPenUp) == 1 &&
              up->data.pen.flags == 0,
          "a pen drawn off the window lifts there once, holding nothing");
    CHECK(Count(program, mwin_eventPenButtonDown) == 1 &&
              Count(program, mwin_eventPenButtonUp) == 1,
          "and its button is let go once");
}

static void Advance(Program* program, mwinContext* context)
{
    if (program->phase == phaseCreate)
    {
        mwinNativeHandles handles;
        CHECK(mwinWindow_GetNativeHandles(context, program->window, &handles) == mwin_success,
              "the window's HWND");
        program->hwnd = handles.handles.win32.hwnd;
        // Nothing of the desktop's may cover the points touched, and the
        // screen has room beside the window.
        SetWindowPos(program->hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOSIZE);
    }
    else if (program->phase == phaseTouch)
    {
        CheckTouch(program);
    }
    else if (program->phase == phaseCancelDown)
    {
        program->cancelled = Find(program, mwin_eventTouchDown)->data.touch.id;
    }
    else if (program->phase == phaseCancelled)
    {
        // A lifting Windows refused would leave nothing to read, so "no
        // lifting after" would hold for no reason.
        CHECK(program->lifted, "the lift taken");
        const mwinEvent* cancelled = Find(program, mwin_eventTouchCancelled);
        CHECK(cancelled->data.touch.id == program->cancelled &&
                  Find(program, mwin_eventTouchUp) == nullptr,
              "a touch Windows takes: cancelled, its id, and no lifting after");
    }
    else if (program->phase == phasePen)
    {
        CheckPen(program);
    }
    else if (program->phase == phasePenTaken)
    {
        CheckPenTaken(program);
        PenUp(program);
    }
    else if (program->phase == phasePenLifted)
    {
        CHECK(Find(program, mwin_eventPenUp)->data.pen.flags == mwin_penBarrel &&
                  Find(program, mwin_eventPenButtonUp) == nullptr &&
                  Count(program, mwin_eventPenButtonDown) == 1,
              "a pen lifted over the window with its button held keeps it");
    }
    else if (program->phase == phasePenLeft)
    {
        CHECK(Find(program, mwin_eventPenButtonUp)->data.pen.flags == 0 &&
                  At(program, Find(program, mwin_eventPenButtonUp)->data.pen.position, 200.0f,
                     150.0f),
              "a pen that hovers off the window lets go of its button where it was");
    }
    else if (program->phase == phasePenDrawnOff)
    {
        CheckPenDrawnOff(program);
        PenUp(program);
    }
    program->phase += 1;
    program->startMs = GetTickCount64();
    if (program->phase != phaseDone)
    {
        SendGesture(program);
    }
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
    ULONGLONG now = GetTickCount64();
    if (Ready(program))
    {
        Advance(program, context);
    }
    else if (now - program->startMs > DEADLINE_MS)
    {
        (void)printf("timed out in phase %d\n", (int)program->phase);
        Dump(program);
        program->timedOut = true;
        return mwin_frameStop;
    }
    else if (program->phase == phaseCancelDown)
    {
        // An injected touch not updated for a while is cancelled by
        // Windows itself, and a second down for it is refused: it is kept
        // down until the backend has read it.
        const POINTER_FLAGS contact = POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT;
        if (!Touch(program, 100, 80, POINTER_FLAG_UPDATE | contact))
        {
            // The down was lost: it is sent again.
            (void)Touch(program, 100, 80, POINTER_FLAG_DOWN | contact);
        }
    }
    else if (program->phase == phasePenDown)
    {
        // Kept down as the touch is, until the backend has read it.
        const POINTER_FLAGS contact = POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT;
        if (!Pen(program, 200, 150, POINTER_FLAG_UPDATE | contact, PEN_FLAG_BARREL))
        {
            // The down was lost: it is sent again.
            (void)PenDown(program);
        }
    }
    else if (program->phase != phaseCreate && program->phase != phaseCancelled &&
             program->phase != phasePenTaken && now - program->sentMs > RESEND_MS)
    {
        Dump(program);
        (void)printf("  phase %d: sent again\n", (int)program->phase);
        SendGesture(program);
    }
    else
    {
        // hygiene: yields between frames; the wait ends on a report, within the deadline
        Sleep(1);
    }
    return program->phase == phaseDone ? mwin_frameStop : mwin_frameContinue;
}

// A function of user32, its bytes copied: a FARPROC is no function of
// the right type to cast.
static void Load(const char* name, void* function, size_t size)
{
    FARPROC found = GetProcAddress(GetModuleHandleW(L"user32.dll"), name);
    memcpy(function, (const void*)&found, size);
}

int main(void)
{
    Program program = {0};
    CreateFunction create = nullptr;
    DestroyFunction destroy = nullptr;
    Load("CreateSyntheticPointerDevice", (void*)&create, sizeof(create));
    Load("DestroySyntheticPointerDevice", (void*)&destroy, sizeof(destroy));
    Load("InjectSyntheticPointerInput", (void*)&program.inject, sizeof(program.inject));
    if (create == nullptr || destroy == nullptr || program.inject == nullptr ||
        !InitializeTouchInjection(1, TOUCH_FEEDBACK_NONE))
    {
        // hygiene: no pointer injection on this Windows is a skip; CI has it
        return 77;
    }
    program.pen = create(PT_PEN, 1, POINTER_FEEDBACK_NONE);
    if (program.pen == nullptr)
    {
        // hygiene: no synthetic pen on this Windows is a skip; CI has it
        return 77;
    }
    HHOOK hook = SetWindowsHookExW(WH_GETMESSAGE, OnMessage, nullptr, GetCurrentThreadId());
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.user = &program;
    CHECK(mwinRun(&def) == mwin_success, "the program runs on Windows");
    CHECK(!program.timedOut, "every phase completes in time");
    CHECK(program.phase == phaseDone, "every phase ran");
    destroy(program.pen);
    UnhookWindowsHookEx(hook);
    return s_failures == 0 ? 0 : 1;
}
