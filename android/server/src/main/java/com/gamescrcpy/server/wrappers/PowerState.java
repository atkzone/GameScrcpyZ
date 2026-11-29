package com.gamescrcpy.server.wrappers;

import android.content.Context;
import android.os.Build;
import android.os.IInterface;
import android.os.PowerManager;
import android.os.SystemClock;
import java.lang.reflect.Method;

// Reading and nudging the device's power state. `interactive()` answers "is the screen on", which
// the mirror asks before it decides whether a double tap should wake the phone or darken it.
//
// `userActivity()` keeps the device awake: the panel can be turned off while mirroring (to save the
// battery and the eyes) without the phone falling asleep, because a phone that dozes treats the next
// touch or key as the one that wakes it -- a swipe that does nothing, a Home that has to be pressed
// twice. scrcpy calls this "stay awake", and it is the missing half of "turn the screen off but keep
// the picture and the input working". Without it the phone times out after a while and the very bug
// this file was written to prevent comes back.
public final class PowerState {

    // The event AOSP uses for "the user is still here": not a real key or touch, just a sign of life
    // that resets the sleep timer. `PowerManager.USER_ACTIVITY_EVENT_OTHER` is hidden, so the value
    // is spelled out.
    private static final int USER_ACTIVITY_EVENT_OTHER = 0;

    private static IInterface manager;
    private static Method userActivity;

    private PowerState() {
    }

    public static boolean interactive() {
        final Context context = ProcessEnvironment.context();
        final PowerManager power = context != null ? context.getSystemService(PowerManager.class) : null;
        return power == null || power.isInteractive();
    }

    // Reset the sleep timer so the phone does not doze while it is being used from the computer.
    // The shell user reaches the effect through IPowerManager.userActivity, which is what scrcpy
    // does and what keeps working on ROMs that gate the public PowerManager API.
    public static void userActivity() {
        final Method method = userActivityMethod();
        if (method == null) {
            return;
        }
        try {
            final long now = SystemClock.uptimeMillis();
            if (Build.VERSION.SDK_INT >= 31) {
                method.invoke(manager, 0, now, USER_ACTIVITY_EVENT_OTHER, 0);
            } else {
                method.invoke(manager, now, USER_ACTIVITY_EVENT_OTHER, 0);
            }
        } catch (ReflectiveOperationException | RuntimeException ignored) {
        }
    }

    private static Method userActivityMethod() {
        if (userActivity != null) {
            return userActivity;
        }
        try {
            manager = SystemServices.get("power", "android.os.IPowerManager");
            final Class<?> type = manager.getClass();
            userActivity = Build.VERSION.SDK_INT >= 31
                    ? type.getMethod("userActivity", int.class, long.class, int.class, int.class)
                    : type.getMethod("userActivity", long.class, int.class, int.class);
        } catch (PlatformException | ReflectiveOperationException | RuntimeException e) {
            return null;
        }
        return userActivity;
    }
}
