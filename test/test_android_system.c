// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// The system's facts, locales and Back on Android, in the emulator
// (tools/run_android_app.sh, which puts every setting back): reduced
// motion while the runner's animator scale is 0; the accent from
// Android 12; preferred locales; the time zone, as the
// persist.sys.timezone property has it; the battery unplugged, told
// within the power's look, then, once the power manager holds it unplugged, battery
// saver on; the night mode and the font scale changed, told through the
// activity made anew, with no resize; Back, held, asking the window to
// close once, on its release, and tapped, asking again, the activity
// staying in front; and a Back whose release Android cancels (a back
// gesture pulled away), injected into the test's own window from a
// thread of the test's, asking nothing; and one pressed while the
// keyboard shows, which the input method takes, and let go once the
// program hid it, asking nothing either (both where Android lets an
// application inject into its own window: Android 11 does, Android 15
// asks for INJECT_EVENTS).

#include "test_android_out.h"
#include "test_harness.h"

#include "maul-window/context.h"
#include "maul-window/event.h"
#include "maul-window/input.h"
#include "maul-window/native.h"
#include "maul-window/system.h"
#include "maul-window/window.h"

#include <android/api-level.h>
#include <android/native_activity.h>
#include <android/native_window.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/system_properties.h>
#include <time.h>

#define DEADLINE_NS 20000000000ull
#define FILES       "/data/data/" MWIN_TEST_PACKAGE "/files/"
#define OUT_PATH    FILES "out"
#define LAST_PHASE  10
// Frames until the keyboard, or what a key asked, has settled.
#define SETTLED 60

// KeyEvent's codes and flags.
#define KEYCODE_BACK  4
#define ACTION_DOWN   0
#define ACTION_UP     1
#define FLAG_CANCELED 0x20

// A Back to inject: pressed or let go, and KeyEvent's flags.
typedef struct Press
{
    jint action;
    jint flags;
} Press;

typedef struct Program
{
    int phase;
    uint64_t startNs;
    mwinWindowId window;
    bool themeChanged;
    bool powerChanged;
    bool localeChanged;
    int closeRequests;
    // The window's resizes told since the start.
    int resizes;
    mwinTheme theme;
    int framesAfterClose;
    // When the power manager's state was last asked for.
    uint64_t askedNs;
    ANativeActivity* activity;
    pthread_t injector;
    Press presses[2];
    int pressCount;
    atomic_bool injected;
    atomic_bool refused;
} Program;

static uint64_t NowNs(void)
{
    struct timespec now;
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000ull + (uint64_t)now.tv_nsec;
}

static void Collect(Program* program, mwinContext* context)
{
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        program->themeChanged |= event.kind == mwin_eventThemeChanged;
        program->powerChanged |= event.kind == mwin_eventPowerChanged;
        program->localeChanged |= event.kind == mwin_eventLocaleChanged;
        program->closeRequests += event.kind == mwin_eventCloseRequested;
        program->resizes += program->phase > 0 && event.kind == mwin_eventResized;
    }
}

static mwinSystemFacts FactsOf(mwinContext* context)
{
    mwinSystemFacts facts = {0};
    (void)mwinContext_GetSystemFacts(context, &facts);
    return facts;
}

// Shows a frame, drawn on the CPU: Android 14 and later send nothing to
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

// Injects what the program set of Back into the test's own window:
// Instrumentation waits for each to be handled, which the main thread
// does, so it runs here.
static void* InjectBack(void* user)
{
    Program* program = user;
    JavaVM* vm = program->activity->vm;
    JNIEnv* env = nullptr;
    if ((*vm)->AttachCurrentThread(vm, &env, nullptr) != JNI_OK)
    {
        atomic_store(&program->injected, true);
        return nullptr;
    }
    jclass instruments = (*env)->FindClass(env, "android/app/Instrumentation");
    jobject instrument =
        (*env)->NewObject(env, instruments, (*env)->GetMethodID(env, instruments, "<init>", "()V"));
    jmethodID send =
        (*env)->GetMethodID(env, instruments, "sendKeySync", "(Landroid/view/KeyEvent;)V");
    jclass keys = (*env)->FindClass(env, "android/view/KeyEvent");
    jmethodID make = (*env)->GetMethodID(env, keys, "<init>", "(JJIIIIIII)V");
    jlong now = (jlong)(NowNs() / 1000000u);
    bool refused = false;
    for (int i = 0; i < program->pressCount && !refused; i++)
    {
        jobject event =
            (*env)->NewObject(env, keys, make, now, now + 50 * i, program->presses[i].action,
                              KEYCODE_BACK, 0, 0, -1, 0, program->presses[i].flags);
        (*env)->CallVoidMethod(env, instrument, send, event);
        refused = (*env)->ExceptionCheck(env);
        (*env)->ExceptionClear(env);
    }
    atomic_store(&program->refused, refused);
    (*vm)->DetachCurrentThread(vm);
    atomic_store(&program->injected, true);
    return nullptr;
}

static void Inject(Program* program, int count, Press first, Press second)
{
    program->presses[0] = first;
    program->presses[1] = second;
    program->pressCount = count;
    atomic_store(&program->injected, false);
    CHECK(program->activity != nullptr &&
              pthread_create(&program->injector, nullptr, InjectBack, program) == 0,
          "the injector started");
    program->framesAfterClose = 0;
}

static void AskKeyboard(Program* program, mwinContext* context, bool shown)
{
    CHECK(mwinWindow_RequestVirtualKeyboard(context, program->window, shown, mwin_purposeText,
                                            nullptr) == mwin_success,
          "the keyboard asked for, or asked to hide");
    program->framesAfterClose = 0;
}

// Whether the power manager holds the device unplugged, asked of it each
// second through the runner: it hears of the unplugging after the
// battery's broadcast, which the library reads, seconds after on a fresh
// Android 15, and Android turns battery saver on only for a device it
// holds unplugged, and not again when it hears of the unplugging.
static bool Unplugged(Program* program)
{
    char text[256] = {0};
    FILE* file = fopen(FILES "power", "r");
    if (file != nullptr)
    {
        (void)fread(text, 1, sizeof(text) - 1, file);
        (void)fclose(file);
    }
    if (strstr(text, "mIsPowered=false") != nullptr && strstr(text, "mIsPowered=true") == nullptr)
    {
        return true;
    }
    uint64_t now = NowNs();
    if (now - program->askedNs >= 1000000000u)
    {
        (void)remove(FILES "power");
        printf("adb: sh -c 'dumpsys power | grep mIsPowered | run-as " MWIN_TEST_PACKAGE
               " sh -c \"cat > files/power.part && mv files/power.part files/power\"'\n");
        program->askedNs = now;
    }
    return false;
}

static bool Ready(Program* program, mwinContext* context)
{
    mwinWindowState state = {0};
    (void)mwinWindow_GetState(context, program->window, &state);
    mwinSystemFacts facts = FactsOf(context);
    switch (program->phase)
    {
    case 0:
        return state.focused;
    case 1:
        // Only the power's look can see this: unplugging changes nothing
        // else.
        return program->powerChanged && facts.onBattery == mwin_yes && Unplugged(program);
    case 2:
        return facts.lowPower == mwin_yes;
    case 3:
        return program->themeChanged && facts.theme != program->theme &&
               fabsf(facts.textScale - 1.3f) < 0.01f && state.focused;
    case 4:
        return program->closeRequests >= 2;
    case 5:
        // The program goes on after Back.
        program->framesAfterClose += 1;
        return program->framesAfterClose > 30;
    case 6:
    case 8:
    case 10:
        // Frames after what was injected, for anything it asked.
        program->framesAfterClose += atomic_load(&program->injected) ? 1 : 0;
        return program->framesAfterClose > (program->phase == 8 ? 0 : SETTLED);
    case 7:
    case 9:
        program->framesAfterClose +=
            (state.virtualKeyboard.height > 0.0f) == (program->phase == 7) ? 1 : 0;
        return program->framesAfterClose > SETTLED;
    default:
        return true;
    }
}

static void CheckStart(Program* program, mwinContext* context)
{
    mwinSystemFacts facts = FactsOf(context);
    CHECK(facts.reducedMotion, "reduced motion while animations are off");
    CHECK(facts.hasAccent == (android_get_device_api_level() >= 31), "an accent from Android 12");
    CHECK(!facts.hasAccent || (facts.accent & 0xFFu) == 0xFFu, "the accent opaque");
    CHECK(facts.theme == mwin_themeLight || facts.theme == mwin_themeDark, "a theme");
    CHECK(fabsf(facts.textScale - 1.0f) < 0.01f, "the default text scale");
    CHECK(facts.onBattery == mwin_no && facts.lowPower == mwin_no, "plugged in, no battery saver");
    char locales[256] = {0};
    size_t length = 0;
    CHECK(mwinContext_GetPreferredLocales(context, locales, sizeof(locales), &length) ==
                  mwin_success &&
              length >= 2 && locales[0] >= 'a' && locales[0] <= 'z',
          "preferred locales");
    char zone[MWIN_TIME_ZONE_BYTES];
    char property[PROP_VALUE_MAX] = {0};
    int said = __system_property_get("persist.sys.timezone", property);
    CHECK(mwinContext_GetTimeZone(context, zone, sizeof(zone), &length) == mwin_success &&
              length == (said > 0 ? strlen(property) : 0) && memcmp(zone, property, length) == 0,
          "the time zone the property has");
    program->theme = facts.theme;
}

static void Advance(Program* program, mwinContext* context)
{
    switch (program->phase)
    {
    case 0:
        Paint(program, context);
        CheckStart(program, context);
        printf("adb: dumpsys battery unplug\n");
        break;
    case 1:
        printf("adb: settings put global low_power 1\n");
        break;
    case 2:
        printf("adb: settings put global low_power 0\n");
        printf("adb: dumpsys battery reset\n");
        printf("adb: settings put system font_scale 1.3\n");
        printf("adb: cmd uimode night %s\n", program->theme == mwin_themeDark ? "no" : "yes");
        break;
    case 3:
        CHECK(program->resizes == 0, "the settings changed, the size not: no resize told");
        // Held: its repeats ask nothing. Then tapped, which Android would
        // take for itself, finishing the activity, were Back not the
        // program's (a held one's release is never Android's).
        printf("adb: input keyevent --longpress KEYCODE_BACK\n");
        printf("adb: input keyevent KEYCODE_BACK\n");
        break;
    case 5:
        CHECK(program->closeRequests == 2, "Back, held and tapped, asked once each");
        {
            // Back is the program's: Android did not finish the activity.
            mwinWindowState state = {0};
            (void)mwinWindow_GetState(context, program->window, &state);
            CHECK(state.focused, "the activity still in front after Back");
        }
        {
            // The activity now: the night mode made it anew.
            mwinNativeHandles handles = {0};
            (void)mwinWindow_GetNativeHandles(context, program->window, &handles);
            program->activity = handles.handles.android.activity;
        }
        Inject(program, 2, (Press){ACTION_DOWN, 0}, (Press){ACTION_UP, FLAG_CANCELED});
        break;
    case 6:
        (void)pthread_join(program->injector, nullptr);
        if (atomic_load(&program->refused))
        {
            printf("no Back injected: Android refuses injection here\n");
            program->phase = LAST_PHASE;
            break;
        }
        CHECK(program->closeRequests == 2, "a cancelled Back asks nothing");
        AskKeyboard(program, context, true);
        break;
    case 7:
        Inject(program, 1, (Press){ACTION_DOWN, 0}, (Press){0});
        break;
    case 8:
        (void)pthread_join(program->injector, nullptr);
        AskKeyboard(program, context, false);
        break;
    case 9:
        Inject(program, 1, (Press){ACTION_UP, 0}, (Press){0});
        break;
    case 10:
        (void)pthread_join(program->injector, nullptr);
        CHECK(program->closeRequests == 2, "nor does one whose press the input method took");
        break;
    default:
        break;
    }
    program->phase += 1;
    program->startNs = NowNs();
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    mwinWindowDef def = mwinDefaultWindowDef();
    program->startNs = NowNs();
    // The power manager's state a run before this one may have left.
    (void)remove(FILES "power");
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
    if (program->phase >= 2 && program->phase <= 4)
    {
        // The activity made anew shows a frame of its own.
        Paint(program, context);
    }
    if (Ready(program, context))
    {
        Advance(program, context);
    }
    else if (NowNs() - program->startNs > DEADLINE_NS)
    {
        printf("timed out in phase %d\n", program->phase);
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
