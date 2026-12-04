// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Android's input through the activity's input queue, in the emulator
// (tools/run_android_app.sh): what the system's own input command
// injects, which the test asks the runner for, after a frame shown, as
// Android 14 and later send no touch to a window whose surface never
// showed one, and with the screen at its natural rotation, where the
// window starts at the screen's corner (in landscape Android 11 moves it
// past a phone's cutout, and the command's places are the screen's). A tap and a swipe on the touch
// screen as one touch each, in logical units; a mouse's tap as the left button's click; a stylus's
// tap as the pen touching (where the command marks it a stylus); the A key as its key, its meaning
// and its text; typed text through the virtual keyboard's keys, Shift's press named; Escape taken
// by the program, so that the activity stays, and Menu, which Android counts a system key, left to
// it; and, from Android 13, whose command can scroll, a mouse's wheel; then, on the emulator's
// keyboard, a dead key (Alt and E, a combining acute accent) and A, typing an a with an acute
// accent. quit writes the closing line the runner waits for.

#include "test_android_out.h"
#include "test_harness.h"

#include "maul-window/context.h"
#include "maul-window/event.h"
#include "maul-window/native.h"
#include "maul-window/window.h"

#include <android/api-level.h>
#include <android/native_activity.h>
#include <android/native_window.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define DEADLINE_NS 20000000000ull
#define OUT_PATH    "/data/data/" MWIN_TEST_PACKAGE "/files/out"
#define RECORDS     128
#define LAST_PHASE  9

typedef struct Program
{
    int phase;
    uint64_t startNs;
    mwinWindowId window;
    bool shown;
    // The input records since the phase began, and the text typed.
    mwinEvent records[RECORDS];
    int recordCount;
    char text[64];
    size_t textLength;
    // An on-screen keyboard covered part of the window, which the program
    // never asks for.
    bool keyboard;
    // The window's middle in pixels, and its scale.
    int x;
    int y;
    float scale;
} Program;

static uint64_t NowNs(void)
{
    struct timespec now;
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000ull + (uint64_t)now.tv_nsec;
}

static bool IsInput(mwinEventKind type)
{
    return (type >= mwin_eventKeyDown && type <= mwin_eventPenButtonUp);
}

static void Collect(Program* program, mwinContext* context)
{
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        // A rotation that relaunches the activity takes its surface away
        // and gives it a new one: shown again only on that.
        if (event.kind == mwin_eventShown || event.kind == mwin_eventSurfaceRestored)
        {
            program->shown = true;
        }
        else if (event.kind == mwin_eventSurfaceLost)
        {
            program->shown = false;
        }
        program->keyboard |=
            event.kind == mwin_eventVirtualKeyboardChanged && event.data.rect.height > 0.0f;
        if (event.kind == mwin_eventTextInput &&
            program->textLength + event.data.text.length < sizeof(program->text))
        {
            memcpy(program->text + program->textLength, event.data.text.text,
                   event.data.text.length);
            program->textLength += event.data.text.length;
        }
        if (IsInput(event.kind) && program->recordCount < RECORDS)
        {
            program->records[program->recordCount++] = event;
        }
    }
}

// The first record of a type since the phase began, or null.
static const mwinEvent* Find(const Program* program, mwinEventKind type)
{
    for (int i = 0; i < program->recordCount; i++)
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
    for (int i = 0; i < program->recordCount; i++)
    {
        count += program->records[i].kind == type;
    }
    return count;
}

static const mwinEvent* KeyUpOf(const Program* program, mwinKeyCode code)
{
    for (int i = 0; i < program->recordCount; i++)
    {
        if (program->records[i].kind == mwin_eventKeyUp &&
            program->records[i].data.key.code == code)
        {
            return &program->records[i];
        }
    }
    return nullptr;
}

static bool Near(mwinPosition position, float x, float y)
{
    return fabsf(position.x - x) < 1.0f && fabsf(position.y - y) < 1.0f;
}

// The system setting name holds, or -1 when it cannot be read.
static jint Setting(JNIEnv* env, jobject activity, const char* name)
{
    jclass activities = (*env)->GetObjectClass(env, activity);
    jobject resolver =
        (*env)->CallObjectMethod(env, activity,
                                 (*env)->GetMethodID(env, activities, "getContentResolver",
                                                     "()Landroid/content/ContentResolver;"));
    jclass settings = (*env)->FindClass(env, "android/provider/Settings$System");
    jstring key = (*env)->NewStringUTF(env, name);
    jint value = -1;
    if (resolver != nullptr && settings != nullptr && key != nullptr &&
        !(*env)->ExceptionCheck(env))
    {
        value = (*env)->CallStaticIntMethod(
            env, settings,
            (*env)->GetStaticMethodID(env, settings, "getInt",
                                      "(Landroid/content/ContentResolver;Ljava/lang/String;I)I"),
            resolver, key, -1);
    }
    if ((*env)->ExceptionCheck(env))
    {
        (*env)->ExceptionClear(env);
        value = -1;
    }
    (*env)->DeleteLocalRef(env, key);
    (*env)->DeleteLocalRef(env, settings);
    (*env)->DeleteLocalRef(env, resolver);
    (*env)->DeleteLocalRef(env, activities);
    return value;
}

// Whether the display is at its natural rotation and the window has
// turned with it: taller than wide exactly when the display's natural
// size is, which a tablet's is not. Only once the runner has fixed the
// rotation at 0: before that, a rotation left in the settings may still
// turn the display away from the natural one the window first shows at.
static bool Natural(const Program* program, mwinContext* context, mwinPixelSize size)
{
    mwinNativeHandles handles = {0};
    if (mwinWindow_GetNativeHandles(context, program->window, &handles) != mwin_success ||
        handles.handles.android.activity == nullptr)
    {
        return false;
    }
    ANativeActivity* activity = handles.handles.android.activity;
    JNIEnv* env = activity->env;
    if (Setting(env, activity->clazz, "accelerometer_rotation") != 0 ||
        Setting(env, activity->clazz, "user_rotation") != 0)
    {
        return false;
    }
    jclass activities = (*env)->GetObjectClass(env, activity->clazz);
    jobject display = (*env)->CallObjectMethod(
        env, activity->clazz,
        (*env)->GetMethodID(env, activities, "getDisplay", "()Landroid/view/Display;"));
    bool natural = false;
    if (display != nullptr && !(*env)->ExceptionCheck(env))
    {
        jclass displays = (*env)->GetObjectClass(env, display);
        jint rotation = (*env)->CallIntMethod(
            env, display, (*env)->GetMethodID(env, displays, "getRotation", "()I"));
        jobject mode = (*env)->CallObjectMethod(
            env, display,
            (*env)->GetMethodID(env, displays, "getMode", "()Landroid/view/Display$Mode;"));
        if (mode != nullptr && !(*env)->ExceptionCheck(env))
        {
            jclass modes = (*env)->GetObjectClass(env, mode);
            jint width = (*env)->CallIntMethod(
                env, mode, (*env)->GetMethodID(env, modes, "getPhysicalWidth", "()I"));
            jint height = (*env)->CallIntMethod(
                env, mode, (*env)->GetMethodID(env, modes, "getPhysicalHeight", "()I"));
            natural = !(*env)->ExceptionCheck(env) && rotation == 0 &&
                      (size.height > size.width) == (height > width);
            (*env)->DeleteLocalRef(env, modes);
        }
        (*env)->DeleteLocalRef(env, mode);
        (*env)->DeleteLocalRef(env, displays);
    }
    (*env)->ExceptionClear(env);
    (*env)->DeleteLocalRef(env, display);
    (*env)->DeleteLocalRef(env, activities);
    return natural;
}

static bool Ready(const Program* program, mwinContext* context)
{
    mwinWindowState state = {0};
    (void)mwinWindow_GetState(context, program->window, &state);
    switch (program->phase)
    {
    case 0:
        // The focus comes once the activity's window takes input.
        return program->shown && state.focused && Natural(program, context, state.pixelSize);
    case 1:
    case 2:
        return Find(program, mwin_eventTouchUp) != nullptr;
    case 3:
        return Find(program, mwin_eventButtonUp) != nullptr;
    case 4:
        return Find(program, mwin_eventPenUp) != nullptr ||
               Find(program, mwin_eventTouchUp) != nullptr;
    case 5:
        return KeyUpOf(program, mwin_codeKeyA) != nullptr;
    case 6:
        return program->textLength >= 2;
    case 7:
        return KeyUpOf(program, mwin_codeKeyB) != nullptr;
    case 8:
        return android_get_device_api_level() < 33 || Find(program, mwin_eventWheel) != nullptr;
    case 9:
        return KeyUpOf(program, mwin_codeKeyA) != nullptr;
    default:
        return true;
    }
}

static void CheckTap(const Program* program)
{
    const mwinEvent* down = Find(program, mwin_eventTouchDown);
    const mwinEvent* up = Find(program, mwin_eventTouchUp);
    float x = (float)program->x / program->scale;
    float y = (float)program->y / program->scale;
    CHECK(down != nullptr && up != nullptr && down->data.touch.id == up->data.touch.id &&
              Near(down->data.touch.position, x, y) && Count(program, mwin_eventTouchDown) == 1,
          "a tap: one touch, where it was, in logical units");
    CHECK(Find(program, mwin_eventButtonDown) == nullptr &&
              Find(program, mwin_eventPenDown) == nullptr,
          "a finger is no button and no pen");
}

static void CheckSwipe(const Program* program)
{
    const mwinEvent* down = Find(program, mwin_eventTouchDown);
    const mwinEvent* up = Find(program, mwin_eventTouchUp);
    CHECK(down != nullptr && up != nullptr && Count(program, mwin_eventTouchMoved) >= 1 &&
              up->data.touch.position.x > down->data.touch.position.x + 20.0f,
          "a swipe: down, moves, up further right");
}

static void CheckClick(const Program* program)
{
    const mwinEvent* down = Find(program, mwin_eventButtonDown);
    CHECK(down != nullptr && down->data.pointer.button == mwin_mouseButtonLeft &&
              down->data.pointer.clickCount >= 1 && down->data.pointer.buttons == 1 &&
              Find(program, mwin_eventTouchDown) == nullptr,
          "a mouse's tap: the left button, not a touch");
}

// The input command marks its stylus as one on Android 15 (a finger on
// Android 11, which the touch screen tells as a touch); the versions
// between were not seen, and may do either.
static void CheckStylus(const Program* program)
{
    const mwinEvent* down = Find(program, mwin_eventPenDown);
    bool pen = down != nullptr && (down->data.pen.flags & mwin_penContact) != 0 &&
               Find(program, mwin_eventTouchDown) == nullptr;
    bool touch = down == nullptr && Find(program, mwin_eventTouchDown) != nullptr;
    int level = android_get_device_api_level();
    CHECK(level >= 35   ? pen
          : level <= 30 ? touch
                        : pen || touch,
          "a stylus's tap: the pen touching (a touch where the command sends a finger)");
}

static void CheckKey(const Program* program)
{
    const mwinEvent* down = Find(program, mwin_eventKeyDown);
    CHECK(down != nullptr && down->data.key.code == mwin_codeKeyA && down->data.key.key == 'a' &&
              !down->data.key.repeat,
          "the A key, meaning a");
    CHECK(program->textLength == 1 && program->text[0] == 'a', "typing a");
}

static void CheckTyped(const Program* program, mwinContext* context)
{
    CHECK(program->textLength == 2 && memcmp(program->text, "Hi", 2) == 0, "typed text");
    const mwinEvent* shift = Find(program, mwin_eventKeyDown);
    CHECK(shift != nullptr && shift->data.key.code == mwin_codeShiftLeft &&
              shift->data.key.key == (MWIN_KEY_NAMED | mwin_codeShiftLeft),
          "Shift's press, named");
    CHECK(mwinContext_MapKeyCode(context, mwin_codeKeyH) == 'h', "H learned to mean h");
}

// Alt and E on the emulator's keyboard, whose key map gives a combining
// acute accent; then A, which it combines with.
static void CheckDeadKey(const Program* program)
{
    CHECK(KeyUpOf(program, mwin_codeKeyE) != nullptr, "the accent's key went down and up");
    CHECK(program->textLength == 2 && memcmp(program->text, "\xC3\xA1", 2) == 0,
          "the accent typed nothing alone, and a after it an a with the accent");
}

static void CheckEscape(const Program* program)
{
    const mwinEvent* escape = Find(program, mwin_eventKeyDown);
    CHECK(escape != nullptr && escape->data.key.code == mwin_codeEscape,
          "Escape taken by the program");
    CHECK(Count(program, mwin_eventKeyDown) == 2,
          "Menu, a system key with a code, left to Android");
}

// Shows a frame, drawn on the CPU: Android 14 and later send no touch to
// a window whose surface never showed one.
static void Paint(const Program* program, mwinContext* context)
{
    mwinNativeHandles handles = {0};
    if (mwinWindow_GetNativeHandles(context, program->window, &handles) != mwin_success)
    {
        return;
    }
    ANativeWindow* window = handles.handles.android.window;
    ANativeWindow_Buffer buffer;
    (void)ANativeWindow_setBuffersGeometry(window, 0, 0, AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM);
    if (ANativeWindow_lock(window, &buffer, nullptr) == 0)
    {
        for (int32_t row = 0; row < buffer.height; row++)
        {
            memset((uint8_t*)buffer.bits + (size_t)row * (size_t)buffer.stride * 4u, 0x40,
                   (size_t)buffer.width * 4u);
        }
        (void)ANativeWindow_unlockAndPost(window);
    }
}

static void Advance(Program* program, mwinContext* context)
{
    switch (program->phase)
    {
    case 0:
    {
        Paint(program, context);
        mwinWindowState state = {0};
        (void)mwinWindow_GetState(context, program->window, &state);
        program->x = (int)state.pixelSize.width / 2;
        program->y = (int)state.pixelSize.height / 2;
        program->scale = state.scale;
        printf("adb: input tap %d %d\n", program->x, program->y);
        break;
    }
    case 1:
        CheckTap(program);
        printf("adb: input swipe %d %d %d %d 300\n", program->x, program->y, program->x + 200,
               program->y);
        break;
    case 2:
        CheckSwipe(program);
        printf("adb: input mouse tap %d %d\n", program->x, program->y);
        break;
    case 3:
        CheckClick(program);
        printf("adb: input stylus tap %d %d\n", program->x, program->y);
        break;
    case 4:
        CheckStylus(program);
        program->textLength = 0;
        printf("adb: input keyevent KEYCODE_A\n");
        break;
    case 5:
        CheckKey(program);
        program->textLength = 0;
        printf("adb: input text Hi\n");
        break;
    case 6:
        CheckTyped(program, context);
        printf("adb: input keyevent KEYCODE_ESCAPE\n");
        printf("adb: input keyevent KEYCODE_MENU\n");
        printf("adb: input keyevent KEYCODE_B\n");
        break;
    case 7:
        CheckEscape(program);
        if (android_get_device_api_level() >= 33)
        {
            printf("adb: input mouse scroll %d %d --axis VSCROLL,1\n", program->x, program->y);
        }
        break;
    case 8:
    {
        const mwinEvent* wheel = Find(program, mwin_eventWheel);
        CHECK(wheel == nullptr || wheel->data.wheel.y == 1.0f, "the wheel, a detent away");
        program->textLength = 0;
        // The combining acute accent, which the key map puts on Alt and E,
        // then a.
        printf("adb: input text \xCC\x81"
               "a\n");
        break;
    }
    case 9:
        CheckDeadKey(program);
        break;
    default:
        break;
    }
    program->phase += 1;
    program->recordCount = 0;
    program->startNs = NowNs();
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    mwinWindowDef def = mwinDefaultWindowDef();
    program->startNs = NowNs();
    // At the natural rotation, whatever the test before left; the runner
    // puts the rotation back.
    printf("adb: settings put system accelerometer_rotation 0\n");
    printf("adb: settings put system user_rotation 0\n");
    return mwinCreateWindow(context, &def, &program->window, nullptr);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    Collect(program, context);
    if (program->phase > LAST_PHASE)
    {
        return mwin_frameStop;
    }
    if (Ready(program, context))
    {
        printf("phase %d\n", program->phase);
        Advance(program, context);
    }
    else if (NowNs() - program->startNs > DEADLINE_NS)
    {
        printf("timed out in phase %d after %d records:", program->phase, program->recordCount);
        for (int i = 0; i < program->recordCount; i++)
        {
            const mwinEvent* record = &program->records[i];
            bool key = record->kind == mwin_eventKeyDown || record->kind == mwin_eventKeyUp;
            printf(" %d", (int)record->kind);
            if (key)
            {
                printf("(%d)", (int)record->data.key.code);
            }
        }
        // What text arrived, which names where it came from.
        printf(", text \"%.*s\"\n", (int)program->textLength, program->text);
        s_failures += 1;
        return mwin_frameStop;
    }
    return mwin_frameContinue;
}

static void Quit(mwinContext* context, mwinResult status, void* user)
{
    (void)context;
    Program* program = user;
    CHECK(status == mwin_success, "init succeeded");
    CHECK(program->phase > LAST_PHASE, "every phase ran");
    CHECK(!program->keyboard, "no on-screen keyboard the program did not ask for");
    printf("result: %d failures\n", s_failures);
}

mwinAppDef mwinAndroidMain(void)
{
    static Program program;
    // The runner reads the file with run-as.
    SendOutputTo(OUT_PATH);
    mwinAppDef def = mwinDefaultAppDef();
    def.init = Init;
    def.frame = Frame;
    def.quit = Quit;
    def.user = &program;
    return def;
}
