// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sirac Ozmen

package maul.window.tests;

import android.app.Activity;
import android.app.Application;
import android.os.Bundle;
import android.view.WindowManager;

/**
 * Keeps the display awake in every activity made from now on, as a
 * program's own subclass of the library's activity may in its onCreate,
 * for test_android_keyboard.
 */
public final class OwnFlag implements Application.ActivityLifecycleCallbacks {
    private static final int FLAG = WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON;

    static void install(Activity activity) {
        activity.getApplication().registerActivityLifecycleCallbacks(new OwnFlag());
    }

    static boolean kept(Activity activity) {
        return (activity.getWindow().getAttributes().flags & FLAG) != 0;
    }

    @Override
    public void onActivityCreated(Activity activity, Bundle state) {
        activity.getWindow().addFlags(FLAG);
    }

    @Override
    public void onActivityStarted(Activity activity) {}

    @Override
    public void onActivityResumed(Activity activity) {}

    @Override
    public void onActivityPaused(Activity activity) {}

    @Override
    public void onActivityStopped(Activity activity) {}

    @Override
    public void onActivitySaveInstanceState(Activity activity, Bundle state) {}

    @Override
    public void onActivityDestroyed(Activity activity) {}
}
