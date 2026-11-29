package com.gamescrcpy.server.device;

import com.gamescrcpy.server.Log;
import com.gamescrcpy.server.wrappers.DisplayBrightness;
import com.gamescrcpy.server.wrappers.DisplayPower;
import com.gamescrcpy.server.wrappers.PlatformException;
import com.gamescrcpy.server.wrappers.PowerState;

// Darkens the phone's screen while the picture keeps arriving here.
//
// Two ways of doing that, and the choice is not cosmetic: `setDisplayPowerMode(OFF)` tells Android
// the display is off, and the input policy then swallows the first event after it -- the touch or key
// that would have woken the phone. On the phones that behave that way a swipe does nothing, Home has
// to be pressed twice and Recents opens the last app on the second press, all of which stop as soon
// as the screen is lit. Dimming the backlight instead leaves the display powered, so the input path
// is exactly the one a lit screen takes. The power mode stays available as the fallback for a phone
// whose backlight cannot be overridden.
//
// How dark: `DisplayBrightness` owns that answer and never sends zero. Zero nits is how the
// compositor spells "display off", and it then stops composing -- the mirror freezes on its last
// frame while the phone keeps taking input, which looks exactly like a broken injection. The floor
// it uses is the bottom of the brightness slider: barely lit, but still a display that produces
// frames.
public final class ScreenPower {

    interface Power {
        void set(boolean on) throws PlatformException;
    }

    interface Brightness {
        void set(float value) throws PlatformException;
    }

    interface Interactive {
        boolean get();
    }

    private enum Off {
        None,
        Dimmed,
        PoweredOff,
    }

    // What -1 means to the backlight: hand it back to the system's own policy. Zero means "as dark
    // as the panel can be while still being a display": `DisplayBrightness` picks the floor.
    private static final float SYSTEM_BRIGHTNESS = -1f;
    private static final float DARK = 0f;

    private final Power power;
    private final Brightness brightness;
    private final Interactive interactive;
    private Off off = Off.None;

    public ScreenPower(DisplayPower power, DisplayBrightness brightness) {
        this(power::set, brightness == null ? null : brightness::set, PowerState::interactive);
    }

    ScreenPower(Power power, Brightness brightness, Interactive interactive) {
        this.power = power;
        this.brightness = brightness;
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
        if (brightness != null) {
            try {
                // A dark backlight only means anything on a display that is powered, so a phone that
                // fell asleep on its own is woken to the normal mode first.
                if (!interactive.get()) {
                    power.set(true);
                }
                brightness.set(DARK);
                off = Off.Dimmed;
                Log.i("the backlight is at its floor while mirroring; input is left alone");
                return;
            } catch (PlatformException e) {
                Log.w("the backlight cannot be overridden, turning the display off instead", e);
            }
        }
        power.set(false);
        off = Off.PoweredOff;
        Log.i("screen turned off while mirroring");
    }

    private void turnOn() throws PlatformException {
        switch (off) {
        case Dimmed:
            off = Off.None;
            brightness.set(SYSTEM_BRIGHTNESS);
            // Whoever pressed the power button while the picture was dark left the display off.
            if (!interactive.get()) {
                power.set(true);
            }
            Log.i("the screen is lit again");
            return;
        case PoweredOff:
            off = Off.None;
            power.set(true);
            Log.i("screen turned back on");
            return;
        default:
            return;
        }
    }

    public synchronized void restore() {
        if (off == Off.None) {
            return;
        }
        try {
            turnOn();
        } catch (PlatformException e) {
            Log.w("cannot give the screen back", e);
        }
    }
}
