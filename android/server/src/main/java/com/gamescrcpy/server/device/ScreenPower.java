package com.gamescrcpy.server.device;

import com.gamescrcpy.server.Log;
import com.gamescrcpy.server.wrappers.Backlight;
import com.gamescrcpy.server.wrappers.PlatformException;

// Darkens the phone's screen while the picture keeps arriving here.
//
// The screen is darkened by dimming the backlight to its minimum (through the system brightness
// settings), leaving the display in its normal power mode. That is the one combination that keeps
// every frame flowing: on Android 15+ (and OEM builds like ColorOS 17) switching the display power
// mode off makes the compositor stop composing, so the mirror freezes on the last picture while the
// phone keeps responding. The input policy only treats the next touch or key as a wakeup when the
// *device* has dozed, not when the panel is merely dark, so the companion `PowerState.userActivity()`
// timer still keeps the phone awake while it is used from the computer.
//
// An earlier attempt turned the panel power off instead (`SurfaceControl.setDisplayPowerMode`). It
// dimmed the screen but froze the stream on Android 17, and a still earlier attempt used the
// reflection-only `SurfaceControl.setDisplayBrightness`, which Android 17's brightness loop
// overrides. Writing the `screen_brightness` system setting is the path scrcpy's own guidance points
// at for "off but still streaming".
public final class ScreenPower {

    private final Backlight backlight;
    private boolean off;

    public ScreenPower(Backlight backlight) {
        this.backlight = backlight;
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
        backlight.dim();
        off = true;
        Log.i("screen dimmed while mirroring; the device stays awake");
    }

    private void turnOn() {
        if (!off) {
            return;
        }
        off = false;
        backlight.restore();
        Log.i("screen brightness given back");
    }

    public synchronized void restore() {
        if (!off) {
            return;
        }
        off = false;
        backlight.restore();
    }
}
