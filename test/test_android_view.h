// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen
//
// What the keyboard's Android tests share: a picture for the window, and
// whether the activity's view is an editor, as a keyboard needs.

#ifndef MAUL_WINDOW_TEST_ANDROID_VIEW_H
#define MAUL_WINDOW_TEST_ANDROID_VIEW_H

#include "maul-window/native.h"
#include "maul-window/window.h"

#include <android/native_activity.h>
#include <android/native_window.h>
#include <string.h>

// Calls a method of an object by name; an object result as a local
// reference.
static inline jobject CallObject(JNIEnv* env, jobject object, const char* name,
                                 const char* signature)
{
    jclass type = (*env)->GetObjectClass(env, object);
    jobject result =
        (*env)->CallObjectMethod(env, object, (*env)->GetMethodID(env, type, name, signature));
    (*env)->DeleteLocalRef(env, type);
    return result;
}

// Whether the activity's focused view says it is an editor, which it does
// while the keyboard is asked for.
static inline bool IsEditor(JNIEnv* env, ANativeActivity* activity)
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

// Shows a frame, drawn on the CPU: Android 14 and later send nothing to
// a window whose surface never showed one.
static inline void Paint(mwinContext* context, mwinWindowId window)
{
    mwinNativeHandles handles = {0};
    if (mwinWindow_GetNativeHandles(context, window, &handles) != mwin_success)
    {
        return;
    }
    ANativeWindow* native = handles.handles.android.window;
    ANativeWindow_Buffer buffer;
    (void)ANativeWindow_setBuffersGeometry(native, 0, 0, AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM);
    if (ANativeWindow_lock(native, &buffer, nullptr) == 0)
    {
        for (int32_t row = 0; row < buffer.height; row++)
        {
            memset((uint8_t*)buffer.bits + (size_t)row * (size_t)buffer.stride * 4u, 0x40,
                   (size_t)buffer.width * 4u);
        }
        (void)ANativeWindow_unlockAndPost(native);
    }
}

#endif
