// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// Input methods, the on-screen keyboard and the insets on Android, in the
// emulator (tools/run_android_app.sh). The window drawn behind the bars
// has a safe area; the keyboard, asked for, covers the bottom of the
// window and goes when asked to. The test calls the activity's input
// connection as an input method would (through JNI, the user's typing
// being out of its reach): committed text as text, compositions told
// while the window accepts text and kept as its caret moves, a carriage
// return and line feed and a tab as one Enter and Tab, deletions outside a composition
// and sent keys as keys, with their modifiers; a composition dropped
// when the window stops accepting text, not committed when the input
// method closes its old connection, and none told while it does not; a
// composition committed when the keyboard, or another purpose, is asked
// for, which starts the input method anew;
// each purpose's input type, nothing corrected or completed. Insets told
// again alike change neither the safe area nor the keyboard. With a
// limit of 256 bytes of text a window, a commit and then a composition of
// 257 bytes are told as a reset each, with no text, and nothing is
// allocated for them. Asked for as the screen is turned, which makes the
// activity anew, the keyboard and its purpose are the new activity's too,
// and a composition ends. The keyboard shown after it is asked for another
// purpose is test_android_ime_purpose.c's.

#include "test_android_app.h"
#include "test_android_out.h"
#include "test_harness.h"

#include "maul-window/context.h"
#include "maul-window/event.h"
#include "maul-window/input.h"
#include "maul-window/native.h"
#include "maul-window/window.h"

#include <android/input.h>
#include <android/native_activity.h>
#include <android/native_window.h>
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define DEADLINE_NS 20000000000ull
#define OUT_PATH    "/data/data/" MWIN_TEST_PACKAGE "/files/out"
#define RECORDS     64
#define LAST_PHASE  18
// The test's limit of text a window, and a text one byte past it.
#define TEXT_BYTES 256

// Android's input types (android.text.InputType).
#define TYPE_CLASS_TEXT               0x1
#define TYPE_CLASS_NUMBER             0x2
#define TYPE_TEXT_VARIATION_EMAIL     0x20
#define TYPE_TEXT_FLAG_NO_SUGGESTIONS 0x80000
#define KEYCODE_DEL                   67

// A record kept past its frame, with its text copied.
typedef struct Record
{
    mwinEventKind type;
    mwinKeyCode code;
    mwinModifiers modifiers;
    char text[32];
    ptrdiff_t caret;
    size_t selectionStart;
    size_t selectionEnd;
    uint32_t segments;
} Record;

typedef struct Program
{
    int phase;
    uint64_t startNs;
    mwinWindowId window;
    bool shown;
    int completions;
    Record records[RECORDS];
    int recordCount;
    // The connection a composition was left in (a global reference).
    jobject composing;
    // The safe area's and the keyboard's changes told, and when the last
    // came.
    int safeAreas;
    int keyboards;
    uint64_t insetsNs;
    // Resets told since the last phase began.
    int resets;
    // The surface that was last given a picture.
    uint32_t painted;
    // How the screen was before it is turned.
    bool wasPortrait;
} Program;

// A text one byte past the limit.
static const char* TooLong(void)
{
    static char text[TEXT_BYTES + 2];
    memset(text, 'a', TEXT_BYTES + 1);
    return text;
}

// Blocks asked of the allocator while counting.
static bool s_counting;
static int s_allocations;

static void* Allocate(size_t size, size_t alignment, void* user)
{
    (void)user;
    s_allocations += s_counting;
    // aligned_alloc takes no alignment under a pointer's.
    return alignment <= alignof(max_align_t)
               ? malloc(size)
               : aligned_alloc(alignment, (size + alignment - 1) / alignment * alignment);
}

static void Release(void* memory, size_t size, size_t alignment, void* user)
{
    (void)size;
    (void)alignment;
    (void)user;
    free(memory);
}

static uint64_t NowNs(void)
{
    struct timespec now;
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000ull + (uint64_t)now.tv_nsec;
}

static void Keep(Program* program, const mwinEvent* event)
{
    if (program->recordCount >= RECORDS)
    {
        return;
    }
    Record* record = &program->records[program->recordCount++];
    *record = (Record){.type = event->kind};
    const char* text = nullptr;
    size_t length = 0;
    if (event->kind == mwin_eventKeyDown || event->kind == mwin_eventKeyUp)
    {
        record->code = event->data.key.code;
        record->modifiers = event->data.key.modifiers;
    }
    else if (event->kind == mwin_eventTextInput)
    {
        text = event->data.text.text;
        length = event->data.text.length;
    }
    else
    {
        const mwinPreeditEvent* preedit = &event->data.preedit;
        text = preedit->text;
        length = preedit->length;
        record->caret = preedit->caret;
        record->selectionStart = preedit->selectionStart;
        record->selectionEnd = preedit->selectionEnd;
        record->segments = preedit->segmentCount;
    }
    if (text != nullptr && length < sizeof(record->text))
    {
        memcpy(record->text, text, length);
    }
}

static void Collect(Program* program, mwinContext* context)
{
    mwinEvent event;
    while (mwinContext_NextEvent(context, &event) == mwin_success)
    {
        program->shown |= event.kind == mwin_eventShown;
        program->completions += event.kind == mwin_eventRequestCompleted;
        program->safeAreas += event.kind == mwin_eventSafeAreaChanged;
        program->keyboards += event.kind == mwin_eventVirtualKeyboardChanged;
        program->resets += event.kind == mwin_eventInputStateReset;
        if (event.kind == mwin_eventSafeAreaChanged ||
            event.kind == mwin_eventVirtualKeyboardChanged)
        {
            program->insetsNs = NowNs();
        }
        if (event.kind == mwin_eventKeyDown || event.kind == mwin_eventKeyUp ||
            event.kind == mwin_eventTextInput || event.kind == mwin_eventImePreedit)
        {
            Keep(program, &event);
        }
    }
}

static mwinWindowState StateOf(const Program* program, mwinContext* context)
{
    mwinWindowState state = {0};
    (void)mwinWindow_GetState(context, program->window, &state);
    return state;
}

// Calls a method of an object by name; an object result as a local
// reference.
static jobject CallObject(JNIEnv* env, jobject object, const char* name, const char* signature)
{
    jclass type = (*env)->GetObjectClass(env, object);
    jobject result =
        (*env)->CallObjectMethod(env, object, (*env)->GetMethodID(env, type, name, signature));
    (*env)->DeleteLocalRef(env, type);
    return result;
}

// The activity's focused view's input connection, as an input method
// gets it, and the input type it gives.
static jobject Connection(JNIEnv* env, ANativeActivity* activity, jint* typeOut)
{
    jobject window = CallObject(env, activity->clazz, "getWindow", "()Landroid/view/Window;");
    jobject decor = CallObject(env, window, "getDecorView", "()Landroid/view/View;");
    jobject field = CallObject(env, decor, "findFocus", "()Landroid/view/View;");
    jclass infos = (*env)->FindClass(env, "android/view/inputmethod/EditorInfo");
    jobject info = (*env)->NewObject(env, infos, (*env)->GetMethodID(env, infos, "<init>", "()V"));
    jobject connection = nullptr;
    if (field != nullptr)
    {
        jclass views = (*env)->FindClass(env, "android/view/View");
        jmethodID create = (*env)->GetMethodID(
            env, views, "onCreateInputConnection",
            "(Landroid/view/inputmethod/EditorInfo;)Landroid/view/inputmethod/InputConnection;");
        connection = (*env)->CallObjectMethod(env, field, create, info);
        (*env)->DeleteLocalRef(env, views);
    }
    *typeOut = (*env)->GetIntField(env, info, (*env)->GetFieldID(env, infos, "inputType", "I"));
    (*env)->DeleteLocalRef(env, window);
    (*env)->DeleteLocalRef(env, decor);
    (*env)->DeleteLocalRef(env, field);
    (*env)->DeleteLocalRef(env, infos);
    (*env)->DeleteLocalRef(env, info);
    return connection;
}

// The input method's calls on a connection.
static void Text(JNIEnv* env, jobject connection, const char* name, const char* text)
{
    jclass type = (*env)->FindClass(env, "android/view/inputmethod/InputConnection");
    jmethodID method = (*env)->GetMethodID(env, type, name, "(Ljava/lang/CharSequence;I)Z");
    jstring string = (*env)->NewStringUTF(env, text);
    (void)(*env)->CallBooleanMethod(env, connection, method, string, 1);
    (*env)->DeleteLocalRef(env, string);
    (*env)->DeleteLocalRef(env, type);
}

static void Delete(JNIEnv* env, jobject connection, jint before, jint after)
{
    jclass type = (*env)->FindClass(env, "android/view/inputmethod/InputConnection");
    (void)(*env)->CallBooleanMethod(
        env, connection, (*env)->GetMethodID(env, type, "deleteSurroundingText", "(II)Z"), before,
        after);
    (*env)->DeleteLocalRef(env, type);
}

static void SendKey(JNIEnv* env, jobject connection, jint action, jint code, jint meta)
{
    jclass events = (*env)->FindClass(env, "android/view/KeyEvent");
    jobject event =
        (*env)->NewObject(env, events, (*env)->GetMethodID(env, events, "<init>", "(JJIIII)V"),
                          (jlong)0, (jlong)0, action, code, 0, meta);
    jclass type = (*env)->FindClass(env, "android/view/inputmethod/InputConnection");
    (void)(*env)->CallBooleanMethod(
        env, connection,
        (*env)->GetMethodID(env, type, "sendKeyEvent", "(Landroid/view/KeyEvent;)Z"), event);
    (*env)->DeleteLocalRef(env, type);
    (*env)->DeleteLocalRef(env, event);
    (*env)->DeleteLocalRef(env, events);
}

static void Finish(JNIEnv* env, jobject connection)
{
    jclass type = (*env)->FindClass(env, "android/view/inputmethod/InputConnection");
    (void)(*env)->CallBooleanMethod(env, connection,
                                    (*env)->GetMethodID(env, type, "finishComposingText", "()Z"));
    (*env)->DeleteLocalRef(env, type);
}

static void EditorAction(JNIEnv* env, jobject connection)
{
    jclass type = (*env)->FindClass(env, "android/view/inputmethod/InputConnection");
    (void)(*env)->CallBooleanMethod(
        env, connection, (*env)->GetMethodID(env, type, "performEditorAction", "(I)Z"), 6);
    (*env)->DeleteLocalRef(env, type);
}

static bool IsText(const Record* record, const char* text)
{
    return record->type == mwin_eventTextInput && strcmp(record->text, text) == 0;
}

static bool IsPreedit(const Record* record, const char* text, int32_t caret)
{
    return record->type == mwin_eventImePreedit && strcmp(record->text, text) == 0 &&
           record->caret == caret;
}

static bool IsKey(const Record* record, mwinEventKind type, mwinKeyCode code)
{
    return record->type == type && record->code == code;
}

// A key's press and release at a place of the records.
static bool IsTap(const Program* program, int at, mwinKeyCode code)
{
    return at + 1 < program->recordCount && IsKey(&program->records[at], mwin_eventKeyDown, code) &&
           IsKey(&program->records[at + 1], mwin_eventKeyUp, code);
}

// The records since the phase began, for a failed check.
static void PrintRecords(const Program* program, mwinContext* context)
{
    printf("records:");
    for (int i = 0; i < program->recordCount; i++)
    {
        const Record* record = &program->records[i];
        printf(" %d \"%s\" %d", (int)record->type, record->text, (int)record->caret);
    }
    printf(", composing %d\n", (int)StateOf(program, context).composing);
}

// A composition committed as its input method started anew, and ended.
// Android's own connection, closed by the start, may end its empty
// composition before the old one commits.
static void CheckCommitted(const Program* program, mwinContext* context, const char* text,
                           const char* what)
{
    bool committed = false;
    bool ended = false;
    for (int i = 0; i < program->recordCount; i++)
    {
        const Record* record = &program->records[i];
        committed |= IsText(record, text);
        ended |= record->type == mwin_eventImePreedit && record->caret == -1;
    }
    bool ok = committed && ended && !StateOf(program, context).composing;
    CHECK(ok, what);
    if (!ok)
    {
        PrintRecords(program, context);
    }
}

static bool Ready(const Program* program, mwinContext* context)
{
    mwinWindowState state = StateOf(program, context);
    switch (program->phase)
    {
    case 0:
        return program->shown && state.safeArea.top > 0.0f;
    case 1:
        return state.virtualKeyboard.height > 0.0f;
    case 7:
    case 13:
    case 14:
        return program->completions >= 1;
    case 8:
        return state.virtualKeyboard.height == 0.0f;
    // Android's own insets settled, half a second without a change: the
    // keyboard was seen shown and then hidden, so no report of it is due.
    case 9:
        return state.virtualKeyboard.height == 0.0f && NowNs() - program->insetsNs > 500000000u;
    case 10:
        return program->safeAreas >= 1 && program->keyboards >= 1;
    case 18:
        return ActivityWithSurface(context, program->window) != nullptr && state.focused &&
               (state.pixelSize.width > state.pixelSize.height) == program->wasPortrait;
    default:
        return true;
    }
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

static void CheckKeyboard(const Program* program, mwinContext* context)
{
    mwinWindowState state = StateOf(program, context);
    mwinRect covered = state.virtualKeyboard;
    CHECK(fabsf(covered.y + covered.height - state.size.height) < 1.0f &&
              fabsf(covered.width - state.size.width) < 1.0f && covered.x == 0.0f,
          "the keyboard covers the window's bottom");
}

static void CheckKeys(const Program* program)
{
    CHECK(program->recordCount == 16, "sixteen records");
    if (program->recordCount != 16)
    {
        return;
    }
    CHECK(IsTap(program, 0, mwin_codeBackspace) && IsTap(program, 2, mwin_codeBackspace) &&
              IsTap(program, 4, mwin_codeDelete),
          "a deletion outside a composition as Backspace and Delete");
    CHECK(IsText(&program->records[6], "a") && IsTap(program, 7, mwin_codeEnter) &&
              IsTap(program, 9, mwin_codeTab) && IsText(&program->records[11], "b"),
          "CR LF and a tab in committed text as one Enter and Tab, no text between");
    CHECK(IsTap(program, 12, mwin_codeBackspace), "a key the input method sends");
    CHECK(program->records[12].modifiers ==
                  (mwin_modControl | mwin_modAlt | mwin_modCapsLock | mwin_modNumLock) &&
              program->records[13].modifiers == 0,
          "its modifiers from its meta state: Control, Alt and both locks, then none");
    CHECK(IsTap(program, 14, mwin_codeEnter), "the editor's action as Enter");
}

static void CheckType(const Program* program, mwinContext* context, jint expected, const char* what)
{
    ANativeActivity* activity = ActivityWithSurface(context, program->window);
    CHECK(activity != nullptr, "the activity, to ask its connection");
    if (activity == nullptr)
    {
        return;
    }
    JNIEnv* env = activity->env;
    jint type = 0;
    jobject connection = Connection(env, activity, &type);
    CHECK(connection != nullptr && type == expected, what);
    (*env)->DeleteLocalRef(env, connection);
}

// Tells the activity's insets, as Android does: a safe area and a
// keyboard of the test's own.
static void TellInsets(Program* program, const ANativeActivity* activity)
{
    CHECK(activity != nullptr, "the activity, to tell its insets");
    if (activity == nullptr)
    {
        return;
    }
    JNIEnv* env = activity->env;
    program->safeAreas = 0;
    program->keyboards = 0;
    jclass activities = (*env)->GetObjectClass(env, activity->clazz);
    jlong handle = (*env)->GetStaticLongField(
        env, activities, (*env)->GetStaticFieldID(env, activities, "program", "J"));
    (*env)->CallStaticVoidMethod(
        env, activities, (*env)->GetStaticMethodID(env, activities, "nativeInsets", "(JIIIII)V"),
        handle, 0, 10, 0, 20, 30);
    CHECK(!(*env)->ExceptionCheck(env), "the insets told");
    (*env)->ExceptionClear(env);
    (*env)->DeleteLocalRef(env, activities);
}

// Whether the activity's focused view says it is an editor, which it does
// while the keyboard is asked for.
static bool IsEditor(JNIEnv* env, ANativeActivity* activity)
{
    jobject window = CallObject(env, activity->clazz, "getWindow", "()Landroid/view/Window;");
    jobject decor = CallObject(env, window, "getDecorView", "()Landroid/view/View;");
    jobject field = CallObject(env, decor, "findFocus", "()Landroid/view/View;");
    jclass views = (*env)->FindClass(env, "android/view/View");
    bool editor = field != nullptr &&
                  (*env)->CallBooleanMethod(
                      env, field, (*env)->GetMethodID(env, views, "onCheckIsTextEditor", "()Z"));
    (*env)->DeleteLocalRef(env, window);
    (*env)->DeleteLocalRef(env, decor);
    (*env)->DeleteLocalRef(env, field);
    (*env)->DeleteLocalRef(env, views);
    return editor;
}

// Turns the screen the other way, for which Android makes the activity
// anew, and asks for the keyboard for an address.
static void TurnWithKeyboard(Program* program, mwinContext* context)
{
    mwinWindowState state = StateOf(program, context);
    program->wasPortrait = state.pixelSize.height > state.pixelSize.width;
    printf("adb: settings put system accelerometer_rotation 0\n");
    printf("adb: settings put system user_rotation %d\n", program->wasPortrait ? 1 : 0);
    CHECK(mwinWindow_RequestVirtualKeyboard(context, program->window, true, mwin_purposeEmail,
                                            nullptr) == mwin_success,
          "the keyboard asked for as the screen turns");
}

// A composition record is a notification: a later one replaces one still
// waiting, so the test makes one composition call a frame.
static void Advance(Program* program, mwinContext* context)
{
    ANativeActivity* activity = ActivityWithSurface(context, program->window);
    JNIEnv* env = activity != nullptr ? activity->env : nullptr;
    jint type = 0;
    jobject connection = env != nullptr ? Connection(env, activity, &type) : nullptr;
    const Record* records = program->records;
    int count = program->recordCount;
    mwinRect caret = {10.0f, 10.0f, 1.0f, 20.0f};
    switch (program->phase)
    {
    case 0:
        CHECK(mwinWindow_RequestTextInputCaret(context, program->window, caret, nullptr) ==
                      mwin_success &&
                  mwinWindow_RequestTextInput(context, program->window, true, nullptr) ==
                      mwin_success &&
                  mwinWindow_RequestVirtualKeyboard(context, program->window, true,
                                                    mwin_purposeText, nullptr) == mwin_success,
              "text input and the keyboard asked for");
        break;
    case 1:
        CheckKeyboard(program, context);
        CHECK(type == (TYPE_CLASS_TEXT | TYPE_TEXT_FLAG_NO_SUGGESTIONS), "text, nothing suggested");
        Text(env, connection, "commitText", "h\xc3\xa9");
        Text(env, connection, "setComposingText", "\xe3\x81\xab\xe3\x81\xbb");
        break;
    case 2:
        CHECK(count == 2 && IsText(&records[0], "h\xc3\xa9") &&
                  IsPreedit(&records[1], "\xe3\x81\xab\xe3\x81\xbb", 6) &&
                  records[1].segments == 1 && records[1].selectionStart == 6 &&
                  records[1].selectionEnd == 6,
              "committed text; a composition, its caret at its end in bytes");
        Text(env, connection, "setComposingText", "\xe6\x97\xa5\xe6\x9c\xac");
        break;
    case 3:
        CHECK(count == 1 && IsPreedit(&records[0], "\xe6\x97\xa5\xe6\x9c\xac", 6),
              "the composition converted");
        Text(env, connection, "commitText", "\xe6\x97\xa5\xe6\x9c\xac");
        break;
    case 4:
        CHECK(count == 2 && IsText(&records[0], "\xe6\x97\xa5\xe6\x9c\xac") &&
                  records[1].type == mwin_eventImePreedit && records[1].caret == -1 &&
                  !StateOf(program, context).composing,
              "committed, and the composition ended");
        Delete(env, connection, 2, 1);
        Text(env, connection, "commitText", "a\r\n\tb");
        SendKey(env, connection, 0, KEYCODE_DEL,
                AMETA_CTRL_ON | AMETA_ALT_ON | AMETA_CAPS_LOCK_ON | AMETA_NUM_LOCK_ON);
        SendKey(env, connection, 1, KEYCODE_DEL, 0);
        EditorAction(env, connection);
        break;
    case 5:
        CheckKeys(program);
        Text(env, connection, "setComposingText", "xy");
        program->composing = (*env)->NewGlobalRef(env, connection);
        {
            // The caret moved: the composition stays.
            mwinRect moved = {30.0f, 10.0f, 1.0f, 20.0f};
            CHECK(mwinWindow_RequestTextInputCaret(context, program->window, moved, nullptr) ==
                      mwin_success,
                  "the caret moved while composing");
        }
        break;
    case 6:
        CHECK(count == 1 && IsPreedit(&records[0], "xy", 2),
              "composing, the composition kept as the caret moves");
        program->completions = 0;
        CHECK(mwinWindow_RequestTextInput(context, program->window, false, nullptr) == mwin_success,
              "text input stopped");
        // The input method closes its old connection, which finishes the
        // composition.
        Finish(env, program->composing);
        (*env)->DeleteGlobalRef(env, program->composing);
        break;
    case 7:
        CHECK(count == 1 && records[0].type == mwin_eventImePreedit && records[0].caret == -1 &&
                  !StateOf(program, context).composing,
              "the composition dropped when text input stops, not committed");
        // Not accepting text: no composition is told, committed text is.
        Text(env, connection, "setComposingText", "zz");
        Text(env, connection, "commitText", "zz");
        CHECK(mwinWindow_RequestVirtualKeyboard(context, program->window, false, mwin_purposeText,
                                                nullptr) == mwin_success,
              "the keyboard hidden");
        break;
    case 8:
        CHECK(count == 1 && IsText(&records[0], "zz"),
              "no composition told while not accepting text, its text committed");
        break;
    case 9:
        TellInsets(program, activity);
        break;
    case 10:
        CHECK(program->safeAreas == 1 && program->keyboards == 1,
              "insets told: one change of each");
        // Again, alike, in a frame of its own: the queue merges a frame's
        // changes of one kind.
        TellInsets(program, activity);
        break;
    case 11:
        if (program->safeAreas != 0 || program->keyboards != 0)
        {
            printf("changes: %d of the safe area, %d of the keyboard\n", program->safeAreas,
                   program->keyboards);
        }
        CHECK(program->safeAreas == 0 && program->keyboards == 0, "insets told alike: no change");
        // Composing from hardware keys, the keyboard hidden.
        CHECK(mwinWindow_RequestTextInput(context, program->window, true, nullptr) == mwin_success,
              "text input asked for again");
        Text(env, connection, "setComposingText", "kn");
        program->composing = (*env)->NewGlobalRef(env, connection);
        break;
    case 12:
        CHECK(count == 1 && IsPreedit(&records[0], "kn", 2), "composing, the keyboard hidden");
        program->completions = 0;
        // For the purpose it had: only the keyboard is new.
        CHECK(mwinWindow_RequestVirtualKeyboard(context, program->window, true, mwin_purposeText,
                                                nullptr) == mwin_success,
              "the keyboard asked for while composing");
        // The input method starts anew and closes its old connection,
        // which finishes the composition.
        Finish(env, program->composing);
        (*env)->DeleteGlobalRef(env, program->composing);
        break;
    case 13:
        CheckCommitted(program, context, "kn",
                       "the composition committed when the keyboard is asked for, and ended");
        Text(env, connection, "setComposingText", "pq");
        program->completions = 0;
        CHECK(mwinWindow_RequestVirtualKeyboard(context, program->window, true, mwin_purposeNumber,
                                                nullptr) == mwin_success,
              "a keyboard for a number while composing");
        // The input method starts anew for the purpose and closes its
        // old connection, which finishes the composition.
        Finish(env, connection);
        break;
    case 14:
        CheckCommitted(program, context, "pq",
                       "the composition committed when another purpose is asked for, and ended");
        CheckType(program, context, 0x3002, "a number, signed and decimal");
        // A commit past the limit.
        s_allocations = 0;
        s_counting = true;
        Text(env, connection, "commitText", TooLong());
        s_counting = false;
        break;
    case 15:
        CHECK(count == 0 && program->resets == 1 && s_allocations == 0,
              "a commit past the limit told as a reset, with no text and nothing allocated");
        // A composition past the limit.
        s_allocations = 0;
        s_counting = true;
        Text(env, connection, "setComposingText", TooLong());
        s_counting = false;
        break;
    case 16:
        CHECK(count == 0 && program->resets == 1 && s_allocations == 0,
              "a composition past the limit told as a reset, with no text and nothing allocated");
        Text(env, connection, "setComposingText", "zz");
        break;
    case 17:
        CHECK(count == 1 && IsPreedit(&records[0], "zz", 2), "composing as the screen turns");
        TurnWithKeyboard(program, context);
        break;
    case 18:
        CHECK(!StateOf(program, context).composing, "the composition ended with its activity");
        CHECK(type == (TYPE_CLASS_TEXT | TYPE_TEXT_VARIATION_EMAIL | TYPE_TEXT_FLAG_NO_SUGGESTIONS),
              "the activity made anew is asked for the keyboard's purpose");
        CHECK(env != nullptr && IsEditor(env, activity), "and is an editor, as the keyboard needs");
        break;
    default:
        break;
    }
    if (connection != nullptr)
    {
        (*env)->DeleteLocalRef(env, connection);
    }
    program->phase += 1;
    program->recordCount = 0;
    program->resets = 0;
    program->startNs = NowNs();
}

static mwinResult Init(mwinContext* context, void* user)
{
    Program* program = user;
    mwinWindowDef def = mwinDefaultWindowDef();
    program->startNs = NowNs();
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
    mwinWindowState state = StateOf(program, context);
    if (state.created && !state.surfaceLost && state.surfaceGeneration != program->painted)
    {
        // An activity made anew has a surface that showed nothing yet.
        Paint(program, context);
        program->painted = state.surfaceGeneration;
    }
    if (Ready(program, context))
    {
        printf("phase %d\n", program->phase);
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
    def.context.allocator = (mwinAllocator){Allocate, Release, nullptr};
    def.context.limits.textBytesPerWindow = TEXT_BYTES;
    return def;
}
