// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// A keyboard that must not come back on Android, in the emulator
// (tools/run_android_app.sh). One the user closes with the back key, though
// it was asked for again as it showed, is not shown again by the next
// activity, which a turn of the screen makes. The back key closes one that
// shows without text input too, and only the next back key asks the program
// to close. One asked for and, while the
// program has no activity, asked to hide is not shown by the activity the
// program comes back with: the program's own callback on the main thread
// asks, since no frame runs then. That a
// keyboard asked for does outlive a turn is test_android_ime.c's. A flag
// the program sets itself in each activity, to keep the display awake,
// stays as an activity joins, since the library was not asked for it.

#include "test_android_app.h"
#include "test_android_out.h"
#include "test_android_view.h"
#include "test_harness.h"

#include "maul-window/context.h"
#include "maul-window/event.h"
#include "maul-window/input.h"
#include "maul-window/window.h"

#include <android/choreographer.h>
#include <string.h>
#include <time.h>

#define DEADLINE_NS 20000000000ull
// Longer than a keyboard is gone until the user counts as having closed it.
#define CLOSED_NS 4000000000ull
// How long a keyboard shows until it moves no more.
#define SETTLED_NS 1000000000ull
// How long a new activity is given to show one it should not.
#define SHOWN_NS   1500000000ull
#define OUT_PATH   "/data/data/" MWIN_TEST_PACKAGE "/files/out"
#define START      "adb: am start -n " MWIN_TEST_PACKAGE "/maul.window.Activity\n"
#define LAST_PHASE 9

typedef struct Program
{
    mwinContext* context;
    int phase;
    uint64_t startNs;
    // When what the phase waits for was so first, or 0.
    uint64_t soNs;
    mwinWindowId window;
    uint32_t painted;
    bool wasPortrait;
    // How often the program was asked to close.
    int closes;
    // The activity that ends (a global reference), and what was asked while
    // there was none.
    jobject ending;
    JNIEnv* env;
    mwinResult asked;
    mwinRequestId request;
    int outcome;
} Program;

static uint64_t NowNs(void)
{
    struct timespec now;
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000ull + (uint64_t)now.tv_nsec;
}

static mwinWindowState StateOf(const Program* program, mwinContext* context)
{
    mwinWindowState state = {0};
    (void)mwinWindow_GetState(context, program->window, &state);
    return state;
}

static void Ask(Program* program, mwinContext* context, const char* what)
{
    CHECK(mwinWindow_RequestVirtualKeyboard(context, program->window, true, mwin_purposeText,
                                            nullptr) == mwin_success,
          what);
}

// Whether what the phase waits for is so, and for how long it has to be.
static bool IsSo(const Program* program, mwinContext* context, uint64_t* longNs)
{
    mwinWindowState state = StateOf(program, context);
    bool shows = ActivityWithSurface(context, program->window) != nullptr && state.focused;
    *longNs = 0;
    switch (program->phase)
    {
    case 0:
        return shows;
    case 1:
    case 2:
    case 5:
        *longNs = SETTLED_NS;
        return state.virtualKeyboard.height > 0.0f;
    case 6:
        return shows && state.virtualKeyboard.height == 0.0f;
    case 7:
        return program->closes > 0;
    case 8:
        return state.virtualKeyboard.height > 0.0f;
    case 3:
        *longNs = CLOSED_NS;
        return shows && state.virtualKeyboard.height == 0.0f;
    case 4:
        *longNs = SHOWN_NS;
        return shows && (state.pixelSize.width > state.pixelSize.height) == program->wasPortrait;
    default:
        *longNs = SHOWN_NS;
        return shows && program->ending == nullptr;
    }
}

static bool ShowsNone(const Program* program, mwinContext* context)
{
    ANativeActivity* activity = ActivityWithSurface(context, program->window);
    return activity != nullptr && !IsEditor(activity->env, activity) &&
           StateOf(program, context).virtualKeyboard.height == 0.0f;
}

// Calls a static method of the test's OwnFlag with the activity: what it
// returns, false for none.
static bool OwnFlag(ANativeActivity* activity, const char* name, const char* signature)
{
    if (activity == nullptr)
    {
        return false;
    }
    JNIEnv* env = activity->env;
    jobject loader =
        CallObject(env, activity->clazz, "getClassLoader", "()Ljava/lang/ClassLoader;");
    jclass loaders = (*env)->GetObjectClass(env, loader);
    jstring text = (*env)->NewStringUTF(env, "maul.window.tests.OwnFlag");
    jclass type = (*env)->CallObjectMethod(
        env, loader,
        (*env)->GetMethodID(env, loaders, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;"),
        text);
    jmethodID method =
        type != nullptr ? (*env)->GetStaticMethodID(env, type, name, signature) : nullptr;
    CHECK(method != nullptr, "the test's own class");
    bool result = false;
    if (method != nullptr && strcmp(name, "kept") == 0)
    {
        result = (*env)->CallStaticBooleanMethod(env, type, method, activity->clazz);
    }
    else if (method != nullptr)
    {
        (*env)->CallStaticVoidMethod(env, type, method, activity->clazz);
    }
    (*env)->ExceptionClear(env);
    (*env)->DeleteLocalRef(env, type);
    (*env)->DeleteLocalRef(env, text);
    (*env)->DeleteLocalRef(env, loaders);
    (*env)->DeleteLocalRef(env, loader);
    return result;
}

// Runs on the main thread, with an activity or none: once the one that ends
// is gone, asks to hide the keyboard and has the program come back.
static void WhileNone(int64_t timeNs, void* user)
{
    (void)timeNs;
    Program* program = user;
    JNIEnv* env = program->env;
    jclass type = (*env)->GetObjectClass(env, program->ending);
    bool gone = (*env)->CallBooleanMethod(env, program->ending,
                                          (*env)->GetMethodID(env, type, "isDestroyed", "()Z"));
    (*env)->DeleteLocalRef(env, type);
    if (!gone)
    {
        AChoreographer_postFrameCallback64(AChoreographer_getInstance(), WhileNone, program);
        return;
    }
    (*env)->DeleteGlobalRef(env, program->ending);
    program->ending = nullptr;
    program->asked = mwinWindow_RequestVirtualKeyboard(program->context, program->window, false,
                                                       mwin_purposeText, &program->request);
    printf(START);
}

static void EndActivity(Program* program, mwinContext* context)
{
    ANativeActivity* activity = ActivityWithSurface(context, program->window);
    CHECK(activity != nullptr, "the activity, to end it");
    if (activity == nullptr)
    {
        return;
    }
    program->env = activity->env;
    program->ending = (*activity->env)->NewGlobalRef(activity->env, activity->clazz);
    AChoreographer_postFrameCallback64(AChoreographer_getInstance(), WhileNone, program);
    ANativeActivity_finish(activity);
}

static void Advance(Program* program, mwinContext* context)
{
    switch (program->phase)
    {
    case 0:
        (void)OwnFlag(ActivityWithSurface(context, program->window), "install",
                      "(Landroid/app/Activity;)V");
        // While the window accepts text, the input method gets the keys first,
        // the back key among them.
        CHECK(mwinWindow_RequestTextInput(context, program->window, true, nullptr) == mwin_success,
              "text input");
        Ask(program, context, "the keyboard asked for");
        break;
    case 1:
        // It shows already, so Android tells of no change.
        Ask(program, context, "the keyboard asked for while it shows");
        break;
    case 2:
        // The user closes it: the input method takes the key.
        printf("adb: input keyevent KEYCODE_BACK\n");
        break;
    case 3:
    {
        CHECK(ShowsNone(program, context), "one the user closed is no longer asked for");
        mwinWindowState state = StateOf(program, context);
        program->wasPortrait = state.pixelSize.height > state.pixelSize.width;
        printf("adb: settings put system accelerometer_rotation 0\n");
        printf("adb: settings put system user_rotation %d\n", program->wasPortrait ? 1 : 0);
        break;
    }
    case 4:
        CHECK(ShowsNone(program, context), "and does not come back as the screen turns");
        CHECK(OwnFlag(ActivityWithSurface(context, program->window), "kept",
                      "(Landroid/app/Activity;)Z"),
              "the program's own flag to keep the display awake stays");
        CHECK(mwinWindow_RequestTextInput(context, program->window, false, nullptr) == mwin_success,
              "no text input");
        Ask(program, context, "the keyboard asked for again, alone");
        break;
    case 5:
        printf("adb: input keyevent KEYCODE_BACK\n");
        break;
    case 6:
        CHECK(program->closes == 0, "the back key closes the keyboard, not the program");
        printf("adb: input keyevent KEYCODE_BACK\n");
        break;
    case 7:
        CHECK(program->closes == 1, "the next one asks the program to close");
        Ask(program, context, "the keyboard asked for once more");
        break;
    case 8:
        EndActivity(program, context);
        break;
    default:
        CHECK(program->asked == mwin_success && program->outcome == mwin_outcomeDone,
              "a hide asked for with no activity is done");
        CHECK(ShowsNone(program, context), "and the activity that joins shows no keyboard");
        break;
    }
    program->phase += 1;
    program->startNs = NowNs();
    program->soNs = 0;
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    program->context = context;
    program->outcome = -1;
    mwinWindowDef def = mwinDefaultWindowDef();
    program->startNs = NowNs();
    return mwinCreateWindow(context, &def, &program->window, nullptr);
}

static mwinFrameResult Frame(mwinContext* context, void* user)
{
    Program* program = user;
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        const mwinCompletion* completion = &event.data.completion;
        if (event.kind == mwin_eventRequestCompleted && program->request.index1 != 0 &&
            completion->request.index1 == program->request.index1 &&
            completion->request.generation == program->request.generation)
        {
            program->outcome = (int)completion->outcome;
        }
        program->closes += event.kind == mwin_eventCloseRequested ? 1 : 0;
    }
    if (program->phase > LAST_PHASE)
    {
        return mwin_frameStop;
    }
    mwinWindowState state = StateOf(program, context);
    if (state.created && !state.surfaceLost && state.surfaceGeneration != program->painted)
    {
        Paint(context, program->window);
        program->painted = state.surfaceGeneration;
    }
    uint64_t now = NowNs();
    uint64_t longNs = 0;
    bool so = IsSo(program, context, &longNs);
    program->soNs = !so ? 0 : (program->soNs == 0 ? now : program->soNs);
    if (so && now - program->soNs >= longNs)
    {
        printf("phase %d\n", program->phase);
        Advance(program, context);
    }
    else if (now - program->startNs > DEADLINE_NS)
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
