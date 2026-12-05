// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Fuzzes the pen and touch records of XInput2 events, as the X server
// and its devices report them: tables of pens and touch screens with
// valuators of any number and range from the input's first bytes, read
// again now and then, and events of any device, button, valuator mask
// and fixed-point values.
// A record's kind follows its event; a pen's pressure is from 0 to 1, 0
// while hovering, its tilts within 90 degrees, its eraser flag its
// device's and its contact flag the tip's last state; a touch's id is
// its device's and number's, and its pressure -1 or from 0 to 1, -1 on
// a screen that never had a pressure valuator; a device in neither table makes
// no record.

#include "fuzz_expect.h"
#include "x11_pen.h"
#include "x11_touch.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

#define DEVICES 12

// Takes bytes from the input, or zeros where it ran out.
static void Take(const uint8_t** data, size_t* size, void* out, size_t bytes)
{
    size_t taken = bytes < *size ? bytes : *size;
    memset(out, 0, bytes);
    memcpy(out, *data, taken);
    *data += taken;
    *size -= taken;
}

static double Value(xcb_input_fp3232_t value)
{
    return (double)value.integral + (double)value.frac / 4294967296.0;
}

static bool Unit(float value)
{
    return isfinite(value) && value >= 0.0f && value <= 1.0f;
}

static bool Tilt(float value)
{
    return isfinite(value) && fabsf(value) <= 90.0f;
}

typedef struct Model
{
    mwinX11Pens pens;
    mwinX11Touches touches;
    // Whether each device has been a touch screen with a pressure
    // valuator: a touch going on keeps its last pressure when the devices
    // are read again.
    bool touchPressure[DEVICES];
    // Whether each pen's tip is down, as its events told.
    bool contact[MWIN_X11_PENS];
} Model;

static void AddPens(Model* model, const uint8_t** data, size_t* size)
{
    uint8_t count = 0;
    Take(data, size, &count, 1);
    for (uint8_t i = 0; i < count % (MWIN_X11_PENS + 3); i++)
    {
        struct
        {
            uint8_t device;
            uint8_t eraser;
            uint8_t axes;
            uint8_t numbers[mwin_x11PenAxes];
            xcb_input_fp3232_t ranges[mwin_x11PenAxes][2];
        } pen;
        Take(data, size, &pen, sizeof(pen));
        uint32_t before = model->pens.count;
        mwinX11Pen* added =
            mwinX11AddPen(&model->pens, pen.device % DEVICES, (pen.eraser & 1) != 0);
        ExpectEqual(added == nullptr, before >= MWIN_X11_PENS);
        for (int axis = 0; added != nullptr && axis < mwin_x11PenAxes; axis++)
        {
            if ((pen.axes & (1u << axis)) != 0)
            {
                mwinX11SetPenAxis(added, (mwinX11PenAxis)axis, pen.numbers[axis] % 72,
                                  pen.ranges[axis][0], pen.ranges[axis][1]);
            }
        }
    }
}

static void AddTouchScreens(Model* model, const uint8_t** data, size_t* size)
{
    uint8_t count = 0;
    Take(data, size, &count, 1);
    for (uint8_t i = 0; i < count % (MWIN_X11_TOUCH_DEVICES + 3); i++)
    {
        struct
        {
            uint8_t device;
            uint8_t pressure;
            uint8_t number;
            xcb_input_fp3232_t minimum;
            xcb_input_fp3232_t maximum;
        } screen;
        Take(data, size, &screen, sizeof(screen));
        uint16_t device = screen.device % DEVICES;
        // A device listed twice is found by its first entry.
        bool listed = false;
        for (uint32_t d = 0; d < model->touches.deviceCount; d++)
        {
            listed = listed || model->touches.devices[d].device == device;
        }
        mwinX11TouchDevice* added = mwinX11AddTouchDevice(&model->touches, device);
        if (added == nullptr || listed)
        {
            continue;
        }
        if ((screen.pressure & 1) != 0)
        {
            mwinX11SetTouchPressure(added, screen.number % 72, screen.minimum, screen.maximum);
            model->touchPressure[device] |= Value(screen.maximum) > Value(screen.minimum);
        }
    }
}

static void Pen(Model* model, uint16_t device, uint8_t input, uint8_t button, const uint32_t* mask,
                const xcb_input_fp3232_t* values, int count)
{
    mwinX11Pen* pen = mwinX11FindPen(&model->pens, device);
    if (pen == nullptr)
    {
        return;
    }
    size_t index = (size_t)(pen - model->pens.pens);
    mwinX11PenInput kind = (mwinX11PenInput)(input % 3);
    mwinEvent record = {0};
    int records = mwinX11PenRecordOf(pen, kind, button, (mwinPosition){0.0f, 0.0f}, mask, 2, values,
                                     count, &record);
    if (kind != mwin_x11PenMotion && button != 1 && button != 2)
    {
        ExpectEqual(records, 0);
        return;
    }
    ExpectEqual(records, 1);
    if (kind != mwin_x11PenMotion && button == 1)
    {
        model->contact[index] = kind == mwin_x11PenPress;
        ExpectEqual(record.kind, model->contact[index] ? mwin_eventPenDown : mwin_eventPenUp);
    }
    else if (kind != mwin_x11PenMotion)
    {
        ExpectEqual(record.kind,
                    kind == mwin_x11PenPress ? mwin_eventPenButtonDown : mwin_eventPenButtonUp);
        ExpectEqual(record.data.pen.button, mwin_penButtonBarrel);
    }
    else
    {
        ExpectEqual(record.kind, mwin_eventPenMoved);
    }
    const mwinPenEvent* event = &record.data.pen;
    ExpectEqual((event->flags & mwin_penEraser) != 0, pen->eraser);
    ExpectEqual((event->flags & mwin_penContact) != 0, model->contact[index]);
    Expect(Unit(event->pressure) && (model->contact[index] || event->pressure == 0.0f));
    Expect(Tilt(event->tiltX) && Tilt(event->tiltY));
}

static void Touch(Model* model, uint16_t device, uint8_t input, uint32_t number,
                  const uint32_t* mask, const xcb_input_fp3232_t* values, int count)
{
    bool screen = false;
    for (uint32_t d = 0; d < model->touches.deviceCount; d++)
    {
        screen = screen || model->touches.devices[d].device == device;
    }
    mwinX11TouchInput kind = (mwinX11TouchInput)(input % 3);
    mwinEvent record = {0};
    int records = mwinX11TouchRecordOf(&model->touches, device, kind, number,
                                       (mwinPosition){0.0f, 0.0f}, mask, 2, values, count, &record);
    ExpectEqual(records, screen ? 1 : 0);
    if (records == 0)
    {
        return;
    }
    ExpectEqual(record.kind, kind == mwin_x11TouchBegin    ? mwin_eventTouchDown
                             : kind == mwin_x11TouchUpdate ? mwin_eventTouchMoved
                                                           : mwin_eventTouchUp);
    ExpectEqual((long long)record.data.touch.id, (long long)((uint64_t)device << 32 | number));
    float pressure = record.data.touch.pressure;
    Expect(pressure == -1.0f || Unit(pressure));
    Expect(model->touchPressure[device] || pressure == -1.0f);
}

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    static Model model;
    memset(&model, 0, sizeof(model));
    AddPens(&model, &data, &size);
    AddTouchScreens(&model, &data, &size);
    while (size > 0)
    {
        struct
        {
            uint8_t device;
            uint8_t what;
            uint8_t button;
            uint8_t count;
            uint32_t touch;
            uint32_t mask[2];
            xcb_input_fp3232_t values[8];
        } event;
        Take(&data, &size, &event, sizeof(event));
        uint16_t device = event.device % DEVICES;
        int count = event.count % 9;
        if (event.what % 8 == 7)
        {
            // The devices read again, as when a tablet is plugged in: the
            // pens anew, the touches going on kept.
            model.pens = (mwinX11Pens){0};
            memset(model.contact, 0, sizeof(model.contact));
            AddPens(&model, &data, &size);
            mwinX11ClearTouchDevices(&model.touches);
            AddTouchScreens(&model, &data, &size);
        }
        else if ((event.what & 4) != 0)
        {
            Touch(&model, device, event.what, event.touch, event.mask, event.values, count);
        }
        else
        {
            Pen(&model, device, event.what, event.button % 4, event.mask, event.values, count);
        }
    }
    return 0;
}
