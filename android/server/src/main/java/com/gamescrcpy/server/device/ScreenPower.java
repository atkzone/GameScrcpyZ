package com.gamescrcpy.server.device;

import com.gamescrcpy.server.Log;
import com.gamescrcpy.server.wrappers.DisplayPower;
import com.gamescrcpy.server.wrappers.PlatformException;
import com.gamescrcpy.server.wrappers.PowerState;

// Darkens the phone's screen while the picture keeps arriving here.
//
// The screen is darkened by turning the panel's power mode off (`SurfaceControl.setDisplayPowerMode
// (OFF)`) and leaving the device awake. That is the one combination that keeps every event on the
// path it takes with the screen on: the input policy only treats the next touch or key as a wakeup
// when the *device* has dozed, not when the panel alone is off. The companion piece is
// `PowerState.userActivity()`, which the session calls on a timer so the phone never dozes while it
// is being used from the computer.
//
// An earlier attempt dimmed the backlight instead (`SurfaceControl.setDisplayBrightness`). It was
// dropped: Android 17's brightness policy closes the loop and treats the override as "display off",
// so the compositor stops producing frames and the mirror freezes while the phone keeps working.
// scrcpy reached the same conclusion and also keeps the panel power mode, leaving the Android 15
// `requestDisplayPower` API unused because it does not work as expected.
public final class ScreenPower {

    interface Power {
        void set(boolean on) throws PlatformException;
    }

    interface Interactive {
        boolean get();
    }

    private final Power power;
    private final Interactive interactive;
    private boolean off;

    public ScreenPower(DisplayPower power) {
        this(power::set, PowerState::interactive);
    }

    ScreenPower(Power power, Interactive interactive) {
        this.power = power;
        this.interactive = interactive;
    }

    public synchronized void set(boolean on) throws PlatformException {
        if (on) {
            turnOn();
        } else {
            turnOff();
        }
    }

    private void turnOff() throws PlatformException {
        // A panel that dozed on its own is woken first: the power mode alone is ignored in DOZE, so
        // turning the screen back on later would need a wakeup key, and the whole point is that a
        // dark screen must never cost the next touch or key.
        if (!interactive.get()) {
            power.set(true);
        }
        power.set(false);
        off = true;
        Log.i("screen turned off while mirroring; the device stays awake");
    }

    private void turnOn() throws PlatformException {
        if (!off) {
            return;
        }
        off = false;
        power.set(true);
        Log.i("screen turned back on");
    }

    public synchronized void restore() {
        if (!off) {
            return;
        }
        try {
            turnOn();
        } catch (PlatformException e) {
            Log.w("cannot give the screen back", e);
        }
    }
}
