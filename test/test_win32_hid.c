// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The Win32 generic gamepads (src/win32_hid.c) against a stand-in for
// Raw Input and the HID parser, driven on a context of the test
// backend:
// - of the devices present, a PlayStation 4 pad, an unknown stick and a
//   wheel are gamepads; XInput's pad, a keyboard, a vendor's device and
//   a gamepad without controls are not, and a device found again is one;
// - the pad is mapped by the database's Windows entry, its product
//   string its name, longer than 31 units and cut to the whole
//   characters within 64 bytes, its axes numbered by usage, not by the
//   order its descriptor gives them, and its controls read although its
//   descriptor gives more of a vendor's capabilities of each kind ahead
//   of them, and more of the Button page, than the library reads of a
//   page;
// - its report: buttons, sticks, triggers from whole axes, and the hat
//   as the d-pad;
// - the stick is raw: its buttons in usage order, a signed axis, and a
//   centred hat as two axes after the others;
// - the wheel's axes: X and Rz, then a slider and a dial after them,
//   the dial's single value read as centred, and a hat whose logical
//   range spans all 32 bits, read in the right step;
// - reports of no size read nothing, however many there are;
// - a removed device is gone, and its reports read nothing; the pad's
//   file is closed once named; started for real, Windows' parser loads;
// - a button box's 128 buttons all read, under a context limit of 128,
//   with 66 of them down;
// - with room for one gamepad, a gamepad turned away is found again and
//   added once the one there is unplugged and its removal read.

#include "test_program.h"
#include "win32_hid.h"

#include <string.h>
#include <wchar.h>

// The product string's first 63 bytes: the 'é' after them does not fit.
#define NAME_CUT "Wireless Controller \xC3\xA9 for PlayStation 4, jet black, light bar "

#define PAD      ((HANDLE)0x11)
#define STICK    ((HANDLE)0x22)
#define XINPUT   ((HANDLE)0x33)
#define KEYBOARD ((HANDLE)0x44)
#define VENDOR   ((HANDLE)0x55)
#define WHEEL    ((HANDLE)0x66)
#define EMPTY    ((HANDLE)0x77)
#define LARGE    ((HANDLE)0x88)
#define BOX      ((HANDLE)0x99)

// The box's buttons, all of which the backend reads under the context
// limit the program gives.
#define BOX_READ 128

// A report of the stand-in's: the Button page's usages down, as bits
// from usage 1 and then from usage 65, and each Generic Desktop value by
// usage from X.
typedef struct Report
{
    uint64_t down;
    ULONG values[10];
    uint64_t more;
} Report;

typedef struct Device
{
    HANDLE handle;
    const wchar_t* path;
    USHORT page;
    USHORT usage;
    DWORD vendor;
    DWORD product;
} Device;

#define DEVICES 9

static const Device s_devices[DEVICES] = {
    {PAD, L"\\\\?\\HID#VID_054C&PID_05C4#pad", HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_GAMEPAD,
     0x054C, 0x05C4},
    {STICK, L"\\\\?\\HID#VID_1234&PID_5678#stick", HID_USAGE_PAGE_GENERIC,
     HID_USAGE_GENERIC_JOYSTICK, 0x1234, 0x5678},
    {XINPUT, L"\\\\?\\HID#VID_045E&PID_028E&IG_00#xinput", HID_USAGE_PAGE_GENERIC,
     HID_USAGE_GENERIC_GAMEPAD, 0x045E, 0x028E},
    {KEYBOARD, L"\\\\?\\HID#VID_1111&PID_2222#keyboard", HID_USAGE_PAGE_GENERIC,
     HID_USAGE_GENERIC_KEYBOARD, 0x1111, 0x2222},
    // A gamepad's usage on a vendor's page.
    {VENDOR, L"\\\\?\\HID#VID_3333&PID_4444#vendor", 0xFF00, HID_USAGE_GENERIC_GAMEPAD, 0x3333,
     0x4444},
    {WHEEL, L"\\\\?\\HID#VID_7777&PID_8888#wheel", HID_USAGE_PAGE_GENERIC,
     HID_USAGE_GENERIC_JOYSTICK, 0x7777, 0x8888},
    {EMPTY, L"\\\\?\\HID#VID_9999&PID_AAAA#empty", HID_USAGE_PAGE_GENERIC,
     HID_USAGE_GENERIC_GAMEPAD, 0x9999, 0xAAAA},
    // The pad's buttons, in a report too long for a raw input read.
    {LARGE, L"\\\\?\\HID#VID_BBBB&PID_CCCC#large", HID_USAGE_PAGE_GENERIC,
     HID_USAGE_GENERIC_GAMEPAD, 0xBBBB, 0xCCCC},
    // A stick of 128 buttons.
    {BOX, L"\\\\?\\HID#VID_DDDD&PID_EEEE#box", HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_JOYSTICK,
     0xDDDD, 0xEEEE},
};

static mwinWin32Hid s_hid;
// The pad's file opened and closed.
static int s_opened;
static int s_closed;
static Report s_report;
static HANDLE s_sender;
// The size of each report sent.
static DWORD s_reportSize = sizeof(Report);

static const Device* DeviceOf(HANDLE handle)
{
    for (size_t i = 0; i < DEVICES; i++)
    {
        if (s_devices[i].handle == handle)
        {
            return &s_devices[i];
        }
    }
    return nullptr;
}

// A device unplugged, which the list leaves out.
static HANDLE s_gone;

// The pad's descriptor: a vendor's buttons and values ahead of its own,
// and its buttons given again after them, each past the 32 capabilities
// the library reads of a page.
#define VENDOR_CAPS  33
#define MORE_BUTTONS 32
#define PAD_CAPS     (VENDOR_CAPS + 1 + MORE_BUTTONS)

static UINT WINAPI DeviceList(PRAWINPUTDEVICELIST list, PUINT count, UINT size)
{
    (void)size;
    UINT listed = 0;
    for (size_t i = 0; i < DEVICES && listed < *count; i++)
    {
        if (s_devices[i].handle != s_gone)
        {
            list[listed++] = (RAWINPUTDEVICELIST){s_devices[i].handle, RIM_TYPEHID};
        }
    }
    // Found again: once is all.
    if (s_gone != PAD)
    {
        list[listed++] = (RAWINPUTDEVICELIST){PAD, RIM_TYPEHID};
    }
    return listed;
}

// The preparsed data names its device.
static UINT WINAPI DeviceInfo(HANDLE handle, UINT command, LPVOID data, PUINT size)
{
    const Device* device = DeviceOf(handle);
    if (command == RIDI_DEVICEINFO)
    {
        RID_DEVICE_INFO* info = data;
        info->dwType = RIM_TYPEHID;
        info->hid = (RID_DEVICE_INFO_HID){device->vendor, device->product, 0x0100, device->page,
                                          device->usage};
        return sizeof(*info);
    }
    if (command == RIDI_DEVICENAME)
    {
        UINT units = (UINT)wcslen(device->path) + 1;
        memcpy(data, device->path, units * sizeof(wchar_t));
        return units;
    }
    if (data == nullptr)
    {
        *size = sizeof(HANDLE);
        return 0;
    }
    memcpy(data, &handle, sizeof(HANDLE));
    return sizeof(HANDLE);
}

static HANDLE Owner(PHIDP_PREPARSED_DATA data)
{
    HANDLE handle;
    memcpy(&handle, data, sizeof(handle));
    return handle;
}

static HIDP_VALUE_CAPS Value(USAGE page, USAGE usage, USAGE last, USHORT bits, LONG minimum,
                             LONG maximum)
{
    HIDP_VALUE_CAPS caps = {
        .UsagePage = page, .BitSize = bits, .LogicalMin = minimum, .LogicalMax = maximum};
    caps.IsRange = last != usage;
    if (caps.IsRange)
    {
        caps.Range.UsageMin = usage;
        caps.Range.UsageMax = last;
    }
    else
    {
        caps.NotRange.Usage = usage;
    }
    return caps;
}

static HIDP_BUTTON_CAPS Buttons(USAGE first, USAGE last)
{
    HIDP_BUTTON_CAPS caps = {.UsagePage = HID_USAGE_PAGE_BUTTON, .IsRange = first != last};
    if (caps.IsRange)
    {
        caps.Range.UsageMin = first;
        caps.Range.UsageMax = last;
    }
    else
    {
        caps.NotRange.Usage = first;
    }
    return caps;
}

// The pad's controls in its descriptor's order: a vendor's, then X, Y,
// Z and Rz, the hat, Rx and Ry, and one more vendor's; the stick's buttons 3,
// then 1 and 2, and a signed X and Y; the wheel's X, Rz, a slider, a
// dial of one value and a hat of the widest range, no buttons; none for
// the empty one; the stick's values for the large one and the box.
static USHORT ValueCaps(HANDLE owner, HIDP_VALUE_CAPS* caps)
{
    if (owner == EMPTY)
    {
        return 0;
    }
    if (owner == WHEEL)
    {
        caps[0] =
            Value(HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_X, HID_USAGE_GENERIC_X, 8, 0, 255);
        caps[1] =
            Value(HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_RZ, HID_USAGE_GENERIC_RZ, 8, 0, 255);
        caps[2] = Value(HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_SLIDER, HID_USAGE_GENERIC_SLIDER,
                        8, 0, 255);
        caps[3] =
            Value(HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_DIAL, HID_USAGE_GENERIC_DIAL, 8, 5, 5);
        caps[4] = Value(HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_HATSWITCH,
                        HID_USAGE_GENERIC_HATSWITCH, 32, INT32_MIN, INT32_MAX);
        return 5;
    }
    if (owner == PAD)
    {
        const HIDP_VALUE_CAPS pad[8] = {
            Value(HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_X, HID_USAGE_GENERIC_X, 8, 0, 255),
            Value(HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_Y, HID_USAGE_GENERIC_Y, 8, 0, 255),
            Value(HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_Z, HID_USAGE_GENERIC_Z, 8, 0, 255),
            Value(HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_RZ, HID_USAGE_GENERIC_RZ, 8, 0, 255),
            Value(HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_HATSWITCH, HID_USAGE_GENERIC_HATSWITCH,
                  4, 0, 7),
            Value(HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_RX, HID_USAGE_GENERIC_RX, 8, 0, 255),
            Value(HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_RY, HID_USAGE_GENERIC_RY, 8, 0, 255),
            Value(0xFF00, 0x20, 0x20, 8, 0, 255),
        };
        for (USHORT i = 0; i < VENDOR_CAPS; i++)
        {
            caps[i] = Value(0xFF00, (USAGE)(0x40 + i), (USAGE)(0x40 + i), 8, 0, 255);
        }
        memcpy(&caps[VENDOR_CAPS], pad, sizeof(pad));
        return VENDOR_CAPS + 8;
    }
    caps[0] = Value(HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_X, HID_USAGE_GENERIC_Y, 8, -128, 127);
    caps[1] = Value(HID_USAGE_PAGE_GENERIC, HID_USAGE_GENERIC_HATSWITCH,
                    HID_USAGE_GENERIC_HATSWITCH, 4, 0, 7);
    return 2;
}

// The pad's: a vendor's, then 1 to 14, then each of those again; the
// large one's 1 to 14; the box's 1 to 128; the stick's 3, then 1 and 2.
static USHORT ButtonCapsOf(HANDLE owner, HIDP_BUTTON_CAPS* caps)
{
    if (owner == BOX)
    {
        caps[0] = Buttons(1, 128);
        return 1;
    }
    if (owner == LARGE)
    {
        caps[0] = Buttons(1, 14);
        return 1;
    }
    if (owner == PAD)
    {
        for (USHORT i = 0; i < VENDOR_CAPS; i++)
        {
            caps[i] = Buttons(i + 1, i + 1);
            caps[i].UsagePage = 0xFF00;
        }
        caps[VENDOR_CAPS] = Buttons(1, 14);
        for (USHORT i = 0; i < MORE_BUTTONS; i++)
        {
            caps[VENDOR_CAPS + 1 + i] = Buttons(i % 14 + 1, i % 14 + 1);
        }
        return PAD_CAPS;
    }
    if (owner != STICK)
    {
        return 0;
    }
    caps[0] = Buttons(3, 3);
    caps[1] = Buttons(1, 2);
    return 2;
}

// Hands over a page's capabilities that fit, as Windows' parser does:
// too small a room filled and said, and, as Wine's does, all of them
// counted and none not found.
static NTSTATUS Give(const void* all, size_t size, USHORT total, void* caps, PUSHORT count)
{
    if (total == 0)
    {
        *count = 0;
        return HIDP_STATUS_USAGE_NOT_FOUND;
    }
    USHORT fit = total < *count ? total : *count;
    memcpy(caps, all, fit * size);
    *count = total;
    return fit < total ? HIDP_STATUS_BUFFER_TOO_SMALL : HIDP_STATUS_SUCCESS;
}

static NTSTATUS NTAPI GetCaps(PHIDP_PREPARSED_DATA data, PHIDP_CAPS caps)
{
    HIDP_BUTTON_CAPS buttons[PAD_CAPS];
    HIDP_VALUE_CAPS values[PAD_CAPS];
    HANDLE owner = Owner(data);
    // The wheel's report fills a raw input read exactly; the large one's
    // would not fit beside the header.
    USHORT fills = (USHORT)(MWIN_WIN32_HID_INPUT_BYTES - offsetof(RAWINPUT, data.hid.bRawData));
    *caps = (HIDP_CAPS){.InputReportByteLength = owner == LARGE   ? MWIN_WIN32_HID_INPUT_BYTES
                                                 : owner == WHEEL ? fills
                                                                  : sizeof(Report),
                        .NumberInputButtonCaps = ButtonCapsOf(owner, buttons),
                        .NumberInputValueCaps = ValueCaps(Owner(data), values)};
    return HIDP_STATUS_SUCCESS;
}

// The capabilities of one page, or of all for page 0; the library asks
// for any link collection and usage.
static NTSTATUS NTAPI ButtonCaps(HIDP_REPORT_TYPE type, USAGE page, USHORT link, USAGE usage,
                                 PHIDP_BUTTON_CAPS caps, PUSHORT count, PHIDP_PREPARSED_DATA data)
{
    (void)type;
    (void)link;
    (void)usage;
    HIDP_BUTTON_CAPS all[PAD_CAPS];
    USHORT total = ButtonCapsOf(Owner(data), all);
    USHORT kept = 0;
    for (USHORT i = 0; i < total; i++)
    {
        all[kept] = all[i];
        kept += page == 0 || all[i].UsagePage == page ? 1 : 0;
    }
    return Give(all, sizeof(all[0]), kept, caps, count);
}

static NTSTATUS NTAPI ValueCapsOf(HIDP_REPORT_TYPE type, USAGE page, USHORT link, USAGE usage,
                                  PHIDP_VALUE_CAPS caps, PUSHORT count, PHIDP_PREPARSED_DATA data)
{
    (void)type;
    (void)link;
    (void)usage;
    HIDP_VALUE_CAPS all[PAD_CAPS];
    USHORT total = ValueCaps(Owner(data), all);
    USHORT kept = 0;
    for (USHORT i = 0; i < total; i++)
    {
        all[kept] = all[i];
        kept += page == 0 || all[i].UsagePage == page ? 1 : 0;
    }
    return Give(all, sizeof(all[0]), kept, caps, count);
}

static NTSTATUS NTAPI Usages(HIDP_REPORT_TYPE type, USAGE page, USHORT link, PUSAGE list,
                             PULONG length, PHIDP_PREPARSED_DATA data, PCHAR report,
                             ULONG reportLength)
{
    (void)type;
    (void)link;
    (void)data;
    Report read = {0};
    memcpy(&read, report, reportLength < sizeof(read) ? reportLength : sizeof(read));
    ULONG count = 0;
    for (USAGE usage = 1; page == HID_USAGE_PAGE_BUTTON && usage <= 128; usage++)
    {
        uint64_t bits = usage <= 64 ? read.down : read.more;
        if ((bits >> ((usage - 1) % 64) & 1u) != 0)
        {
            if (count < *length)
            {
                list[count] = usage;
            }
            count++;
        }
    }
    // As Windows' parser does: too small a list filled and said, and, as
    // Wine's does, every usage down counted.
    ULONG room = *length;
    *length = count;
    return count > room ? HIDP_STATUS_BUFFER_TOO_SMALL : HIDP_STATUS_SUCCESS;
}

static NTSTATUS NTAPI UsageValue(HIDP_REPORT_TYPE type, USAGE page, USHORT link, USAGE usage,
                                 PULONG value, PHIDP_PREPARSED_DATA data, PCHAR report,
                                 ULONG reportLength)
{
    (void)type;
    (void)link;
    (void)data;
    Report read = {0};
    memcpy(&read, report, reportLength < sizeof(read) ? reportLength : sizeof(read));
    if (page != HID_USAGE_PAGE_GENERIC || usage < HID_USAGE_GENERIC_X ||
        usage >= HID_USAGE_GENERIC_X + 10)
    {
        return HIDP_STATUS_USAGE_NOT_FOUND;
    }
    *value = read.values[usage - HID_USAGE_GENERIC_X];
    return HIDP_STATUS_SUCCESS;
}

// The pad's file opens and names it; the stick's names nothing.
static HANDLE WINAPI OpenDevice(LPCWSTR path, DWORD access, DWORD share,
                                LPSECURITY_ATTRIBUTES security, DWORD creation, DWORD flags,
                                HANDLE model)
{
    (void)access;
    (void)share;
    (void)security;
    (void)creation;
    (void)flags;
    (void)model;
    bool pad = wcscmp(path, s_devices[0].path) == 0;
    s_opened += pad ? 1 : 0;
    return pad ? PAD : INVALID_HANDLE_VALUE;
}

static BOOL WINAPI CloseFile(HANDLE file)
{
    s_closed += file == PAD ? 1 : 0;
    return file == PAD;
}

static BOOLEAN NTAPI ProductString(HANDLE file, PVOID buffer, ULONG length)
{
    // 66 units, 68 bytes of UTF-8, the last 'é' across byte 64.
    static const wchar_t name[] = L"Wireless Controller é for PlayStation 4, jet black, "
                                  L"light bar é on";
    if (file != PAD || length < sizeof(name))
    {
        return FALSE;
    }
    memcpy(buffer, name, sizeof(name));
    return TRUE;
}

// A report from the device that sent it last.
static UINT WINAPI InputData(HRAWINPUT input, UINT command, LPVOID data, PUINT size, UINT header)
{
    (void)input;
    (void)command;
    (void)header;
    RAWINPUT* raw = data;
    raw->header = (RAWINPUTHEADER){RIM_TYPEHID, 0, s_sender, 0};
    raw->data.hid.dwSizeHid = s_reportSize;
    raw->data.hid.dwCount = s_reportSize > 0 ? 1 : 3;
    memcpy(raw->data.hid.bRawData, &s_report, sizeof(Report));
    *size = (UINT)(offsetof(RAWINPUT, data.hid.bRawData) + sizeof(Report));
    return *size;
}

static bool Near(float a, float b)
{
    return a - b < 1e-4f && b - a < 1e-4f;
}

// A report of buttons 1 to 64 and then 65 to 128 down, and the values.
static void SendWide(HANDLE device, uint64_t down, uint64_t more, const ULONG values[10])
{
    s_sender = device;
    s_report.down = down;
    s_report.more = more;
    memcpy(s_report.values, values, sizeof(s_report.values));
    mwinWin32HidInput(&s_hid, (HRAWINPUT)0x99, 2);
}

static void Send(HANDLE device, uint64_t down, const ULONG values[10])
{
    SendWide(device, down, 0, values);
}

// The gamepads added: the pad's, the stick's, the wheel's and the box's
// ids.
static void Ids(const Program* program, mwinGamepadId ids[4])
{
    int found = 0;
    for (int i = 0; i < program->eventCount && found < 4; i++)
    {
        if (program->events[i].kind == mwin_eventGamepadAdded)
        {
            ids[found++] = program->events[i].data.gamepad;
        }
    }
}

static void CheckFound(const mwinContext* context, const mwinGamepadId ids[4], int added)
{
    mwinGamepadInfo pad;
    mwinGamepadInfo stick;
    mwinGamepadInfo wheel;
    mwinGamepadInfo box;
    CHECK(added == 4 && mwinGamepad_GetInfo(context, ids[0], &pad) == mwin_success &&
              mwinGamepad_GetInfo(context, ids[1], &stick) == mwin_success &&
              mwinGamepad_GetInfo(context, ids[2], &wheel) == mwin_success &&
              mwinGamepad_GetInfo(context, ids[3], &box) == mwin_success,
          "of the devices, the pad, the stick, the wheel, whose report fills a raw input read, "
          "and the box gamepads, once, and not the one whose report a raw input read cannot "
          "hold");
    CHECK(!box.mapped && box.rawButtonCount == BOX_READ && box.rawAxisCount == 4,
          "the box raw, with all its buttons");
    CHECK(!wheel.mapped && wheel.rawButtonCount == 0 && wheel.rawAxisCount == 6,
          "the wheel raw: four axes and a hat, no buttons");
    CHECK(s_opened >= 1 && s_closed == s_opened, "the pad's file closed once named");
    CHECK(pad.mapped && pad.vendor == 0x054C && pad.product == 0x05C4 && pad.nameLength == 63 &&
              memcmp(pad.name, NAME_CUT, 63) == 0 && pad.battery == -1 && pad.capabilities == 0,
          "the pad mapped, named by its product string cut to whole characters, without rumble "
          "or battery");
    CHECK(!stick.mapped && stick.rawButtonCount == 3 && stick.rawAxisCount == 4 &&
              stick.nameLength == 11 && memcmp(stick.name, "HID gamepad", 11) == 0,
          "the stick raw, with a plain name");
}

static void CheckPad(const mwinContext* context, mwinGamepadId id)
{
    mwinGamepadState state;
    CHECK(mwinGamepad_GetState(context, id, &state) == mwin_success &&
              state.buttons ==
                  (1u << mwin_padFaceSouth | 1u << mwin_padGuide | 1u << mwin_padDpadRight),
          "the pad's buttons, and its hat as the d-pad");
    CHECK(Near(state.axes[mwin_padStickLeftX], 1.0f) &&
              Near(state.axes[mwin_padStickLeftY], -1.0f) &&
              Near(state.axes[mwin_padStickRightX], 1.0f / 255.0f) &&
              Near(state.axes[mwin_padStickRightY], -1.0f),
          "its sticks, Rz numbered after Rx and Ry");
    CHECK(Near(state.axes[mwin_padTriggerLeft], 1.0f) &&
              Near(state.axes[mwin_padTriggerRight], (1.0f + 1.0f / 255.0f) / 2.0f),
          "its triggers from whole axes");
}

// A raw gamepad's buttons and axes, by number: whether they were read.
static bool RawOf(const mwinContext* context, mwinGamepadId id, bool buttons[BOX_READ],
                  float axes[8])
{
    size_t count = 0;
    return mwinGamepad_GetRawButtons(context, id, buttons, BOX_READ, &count) == mwin_success &&
           mwinGamepad_GetRawAxes(context, id, axes, 8, &count) == mwin_success;
}

static void CheckStick(const mwinContext* context, mwinGamepadId id)
{
    bool buttons[BOX_READ] = {0};
    float axes[8] = {0};
    CHECK(RawOf(context, id, buttons, axes) && buttons[0] && !buttons[1] && buttons[2] &&
              Near(axes[0], -1.0f) && Near(axes[1], 1.0f) && Near(axes[2], 0.0f) &&
              Near(axes[3], 0.0f),
          "the stick's buttons in usage order, its signed axes, and its centred hat");
}

static void CheckWheel(const mwinContext* context, mwinGamepadId id)
{
    bool buttons[BOX_READ] = {0};
    float axes[8] = {0};
    CHECK(RawOf(context, id, buttons, axes) && Near(axes[0], 1.0f) && Near(axes[1], -1.0f) &&
              Near(axes[2], 1.0f) && Near(axes[3], 0.0f),
          "the wheel's X and Rz, then its slider and its dial of one value, centred");
    // 0 is the middle of the hat's range: the fifth of its eight steps,
    // down.
    CHECK(Near(axes[4], 0.0f) && Near(axes[5], 1.0f),
          "a hat whose range spans 32 bits read in the right step");
}

// Buttons 1 and 3 down, and all of 65 to 128.
static void CheckBox(const mwinContext* context, mwinGamepadId id)
{
    bool buttons[BOX_READ] = {0};
    float axes[8] = {0};
    bool right = RawOf(context, id, buttons, axes) && buttons[0] && !buttons[1] && buttons[2];
    for (int i = 3; i < BOX_READ; i++)
    {
        right = right && buttons[i] == (i >= 64);
    }
    CHECK(right, "the box's buttons read with 66 of them down");
}

static void Step(Program* program, mwinContext* context, int step)
{
    static mwinGamepadId ids[4];
    Drain(program, context);
    int added = 0;
    for (int i = 0; i < program->eventCount; i++)
    {
        added += program->events[i].kind == mwin_eventGamepadAdded;
    }
    switch (step)
    {
    case 0:
        s_hid = (mwinWin32Hid){.context = context};
        s_hid.api =
            (mwinHidApi){nullptr, DeviceList, DeviceInfo,  InputData, OpenDevice, CloseFile,
                         GetCaps, ButtonCaps, ValueCapsOf, Usages,    UsageValue, ProductString};
        mwinWin32HidFind(&s_hid, 1);
        mwinWin32HidArrive(&s_hid, STICK, 1);
        break;
    case 1:
        Ids(program, ids);
        CheckFound(context, ids, added);
        // Buttons 2 (b1) and 13 (b12); X right, Y up, Z centred, Rx
        // full, Ry half, Rz up; the hat right.
        Send(PAD, 1u << 1 | 1u << 12, (const ULONG[10]){255, 0, 0x80, 255, 0x80, 0, 0, 0, 0, 2});
        // Buttons 1 and 3; X at -128 and Y at 127 as 8-bit values; the
        // hat outside its range.
        Send(STICK, 1u << 0 | 1u << 2, (const ULONG[10]){0x80, 0x7F, 0, 0, 0, 0, 0, 0, 0, 8});
        // X right, Rz left, the slider full, the dial at its one value.
        Send(WHEEL, 0, (const ULONG[10]){255, 0, 0, 0, 0, 0, 255, 5, 0, 0});
        SendWide(BOX, 1u << 0 | 1u << 2, UINT64_MAX, (const ULONG[10]){0x80, 0x80});
        break;
    case 2:
        CheckPad(context, ids[0]);
        CheckStick(context, ids[1]);
        CheckWheel(context, ids[2]);
        CheckBox(context, ids[3]);
        // The rest of the reports' events, more than a step keeps.
        do
        {
            Drain(program, context);
        } while (program->eventCount > 0);
        mwinWin32HidRemove(&s_hid, STICK, 3);
        mwinWin32HidRemove(&s_hid, KEYBOARD, 3);
        Send(STICK, 0, (const ULONG[10]){0});
        // Reports of no size, which would change the pad were they read.
        s_reportSize = 0;
        Send(PAD, 0, (const ULONG[10]){0});
        s_reportSize = sizeof(Report);
        break;
    default:
    {
        mwinGamepadState state;
        CHECK(program->eventCount == 1 && program->events[0].kind == mwin_eventGamepadRemoved &&
                  mwinGamepad_GetState(context, ids[1], &state) == mwin_errorStale,
              "a removed device gone, its reports reading nothing, and reports of no size "
              "reading nothing");
        mwinWin32HidStop(&s_hid);
        // Started for real: Windows' parser loaded from hid.dll.
        static mwinWin32Hid real;
        mwinWin32HidStart(&real, context, 4);
        const mwinHidApi* api = &real.api;
        CHECK(api->library != nullptr && api->getCaps != nullptr && api->buttonCaps != nullptr &&
                  api->valueCaps != nullptr && api->usages != nullptr &&
                  api->usageValue != nullptr && api->productString != nullptr,
              "started for real, the parser loaded");
        mwinWin32HidStop(&real);
        program->done = true;
        break;
    }
    }
}

// With room for one gamepad: the pad is added and the stick and the
// wheel turned away; once the pad is unplugged and the program has read
// its removal, the stick is found again and added.
static void RoomStep(Program* program, mwinContext* context, int step)
{
    Drain(program, context);
    int added = 0;
    for (int i = 0; i < program->eventCount; i++)
    {
        added += program->events[i].kind == mwin_eventGamepadAdded;
    }
    mwinGamepadInfo info;
    switch (step)
    {
    case 0:
        s_hid = (mwinWin32Hid){.context = context};
        s_hid.api =
            (mwinHidApi){nullptr, DeviceList, DeviceInfo,  InputData, OpenDevice, CloseFile,
                         GetCaps, ButtonCaps, ValueCapsOf, Usages,    UsageValue, ProductString};
        mwinWin32HidFind(&s_hid, 1);
        break;
    case 1:
        CHECK(added == 1 &&
                  mwinGamepad_GetInfo(context, program->events[0].data.gamepad, &info) ==
                      mwin_success &&
                  info.vendor == 0x054C,
              "room for one: the pad only");
        s_gone = PAD;
        mwinWin32HidRemove(&s_hid, PAD, 2);
        // Its slot is still held: the program has not read the removal.
        mwinWin32HidPump(&s_hid, 2);
        break;
    case 2:
        CHECK(program->eventCount == 1 && program->events[0].kind == mwin_eventGamepadRemoved,
              "the pad unplugged, nothing added while its slot is held");
        mwinWin32HidPump(&s_hid, 3);
        break;
    default:
        CHECK(added == 1 &&
                  mwinGamepad_GetInfo(context, program->events[0].data.gamepad, &info) ==
                      mwin_success &&
                  info.vendor == 0x1234,
              "the stick turned away is added once there is room");
        mwinWin32HidStop(&s_hid);
        s_gone = nullptr;
        program->done = true;
        break;
    }
}

int main(void)
{
    Program program = {.step = Step};
    mwinContextDef def = mwinDefaultContextDef();
    def.limits.rawButtonsPerGamepad = BOX_READ;
    CHECK(RunWith(&program, def) == mwin_success && program.done, "the program runs");
    Program room = {.step = RoomStep};
    def = mwinDefaultContextDef();
    def.limits.gamepads = 1;
    CHECK(RunWith(&room, def) == mwin_success && room.done, "the program with room for one runs");
    return s_failures == 0 ? 0 : 1;
}
