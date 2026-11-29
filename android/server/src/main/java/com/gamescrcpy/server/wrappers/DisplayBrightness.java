package com.gamescrcpy.server.wrappers;

import android.annotation.SuppressLint;
import android.os.Build;
import android.os.IBinder;
import java.lang.reflect.Method;

// The backlight override, which is how the screen is darkened without telling Android the display is
// off. `setDisplayPowerMode(OFF)` does tell it, and the input policy then treats the first touch or
// key after it as the one that wakes the phone: it is consumed instead of delivered. On ColorOS that
// is a swipe that does nothing, a Home that needs pressing twice and a Recents that opens the last
// app on the second press. Darkening the backlight leaves the display powered, so every event takes
// the path it takes with the screen on.
//
// A backlight of exactly zero is the one value that must never be sent: zero nits is how the
// compositor spells "this display is off", and a display it considers off is not composed at all --
// the mirrored picture then stays on the last frame while the phone itself keeps working (OnePlus 15
// / ColorOS 17, 2026-11-29). `DARKEST` is therefore the floor, roughly the bottom of the brightness
// slider, which is a barely lit panel rather than a dark one, but the one that keeps frames coming.
public final class DisplayBrightness {

    // -1 hands the backlight back to the system's own policy, whatever it was before.
    private static final float RESTORE = -1f;

    // The bottom of the brightness scale on an OLED phone: dim enough to be unreadable in a lit room,
    // still above the value that means "off" to SurfaceFlinger.
    static final float DARKEST = 0.02f;

    private final Method setDisplayBrightness;
    private final DisplayTokens.Tokens tokens;

    private DisplayBrightness(Method setDisplayBrightness, DisplayTokens.Tokens tokens) {
        this.setDisplayBrightness = setDisplayBrightness;
        this.tokens = tokens;
    }

    public static DisplayBrightness create() throws PlatformException {
        if (Build.VERSION.SDK_INT < 31) {
            throw new PlatformException("this phone cannot dim the backlight while mirroring", null);
        }
        try {
            final Class<?> surfaceControl = Class.forName("android.view.SurfaceControl");
            final Method set = surfaceControl.getMethod("setDisplayBrightness", IBinder.class, float.class);
            return new DisplayBrightness(set, DisplayTokens.forSurfaceControl(surfaceControl));
        } catch (ReflectiveOperationException | RuntimeException | LinkageError e) {
            throw new PlatformException("this phone cannot dim the backlight while mirroring", e);
        }
    }

    // 0 asks for the darkest picture the panel can show, -1 gives the backlight back. Anything else
    // is clamped into the range a display accepts; the system's own scale is 0 to 1. The single place
    // that decides how dark "dark" may be, so no caller can freeze the mirror by asking for nothing.
    static float clamp(float value) {
        if (value < 0f) {
            return RESTORE;
        }
        return Math.min(1f, Math.max(DARKEST, value));
    }

    // 0 is dark, -1 gives the backlight back.
    @SuppressLint({"PrivateApi", "DiscouragedPrivateApi"})
    public void set(float value) throws PlatformException {
        final float level = clamp(value);
        try {
            for (IBinder token : tokens.get()) {
                setDisplayBrightness.invoke(null, token, level);
            }
        } catch (ReflectiveOperationException | RuntimeException e) {
            throw new PlatformException("cannot dim the backlight", e);
        }
    }
}
