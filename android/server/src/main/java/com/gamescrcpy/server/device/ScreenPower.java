package com.gamescrcpy.server.device;

import com.gamescrcpy.server.Log;
import com.gamescrcpy.server.wrappers.DisplaySwitch;
import com.gamescrcpy.server.wrappers.PlatformException;

// Turns the phone's physical display off while the picture keeps arriving here.
//
// This is scrcpy's own mechanism: `SurfaceControl.setDisplayPowerMode(POWER_MODE_OFF)` over every
// physical display. It is the only way to actually darken the screen on Android 15+ / ColorOS 17,
// where writing the `screen_brightness` system setting no longer changes the brightness at all (the
// brightness loop owns it and ignores the setting). A still earlier `setDisplayBrightness`
// reflection is overridden by the same loop.
//
// Known OEM limitation: on ColorOS 15/17 (OnePlus) switching the display power off can make the
// compositor stop composing the mirrored virtual display, so the stream freezes on the last picture
// while the phone keeps responding. This is scrcpy issue #6022 and has no workaround upstream; it
// does not happen on stock Android or on older builds (e.g. HarmonyOS 4.2 / Android 12). The
// companion `PowerState.userActivity()` timer still keeps the phone awake so the next touch or key
// is not swallowed by doze.
public final class ScreenPower {

    private final DisplaySwitch displayPower;
    private boolean off;

    public ScreenPower(DisplaySwitch displayPower) {
        this.displayPower = displayPower;
    }

    public synchronized void set(boolean on) throws PlatformException {
        if (on) {
            turnOn();
        } else {
            turnOff();
        }
    }

    private void turnOff() throws PlatformException {
        if (off) {
            return;
        }
        displayPower.set(false);
        off = true;
        Log.i("the display is powered off while mirroring; the device stays awake");
    }

    private void turnOn() {
        if (!off) {
            return;
        }
        off = false;
        try {
            displayPower.set(true);
        } catch (PlatformException e) {
            Log.w("cannot power the display back on", e);
        }
        Log.i("the display is powered back on");
    }

    public synchronized void restore() {
        if (!off) {
            return;
        }
        off = false;
        try {
            displayPower.set(true);
        } catch (PlatformException e) {
            Log.w("cannot power the display back on", e);
        }
    }
}
