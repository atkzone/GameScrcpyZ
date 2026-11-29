package com.gamescrcpy.server.wrappers;

import android.annotation.SuppressLint;
import android.os.IBinder;
import java.lang.reflect.Method;

public final class DisplayPower implements DisplaySwitch {

    static final int POWER_MODE_OFF = 0;
    static final int POWER_MODE_NORMAL = 2;

    private final Method setPowerMode;
    private final DisplayTokens.Tokens tokens;

    private DisplayPower(Method setPowerMode, DisplayTokens.Tokens tokens) {
        this.setPowerMode = setPowerMode;
        this.tokens = tokens;
    }

    public static DisplayPower create() throws PlatformException {
        try {
            final Class<?> surfaceControl = Class.forName("android.view.SurfaceControl");
            return new DisplayPower(surfaceControl.getMethod("setDisplayPowerMode", IBinder.class, int.class),
                    DisplayTokens.forSurfaceControl(surfaceControl));
        } catch (ReflectiveOperationException | RuntimeException | LinkageError e) {
            throw new PlatformException("the screen cannot be turned off here", e);
        }
    }

    @Override
    public void set(boolean on) throws PlatformException {
        setMode(on ? POWER_MODE_NORMAL : POWER_MODE_OFF);
    }

    @SuppressLint({"PrivateApi", "DiscouragedPrivateApi"})
    void setMode(int mode) throws PlatformException {
        try {
            for (IBinder token : tokens.get()) {
                setPowerMode.invoke(null, token, mode);
            }
        } catch (ReflectiveOperationException | RuntimeException e) {
            throw new PlatformException("cannot change the display power mode", e);
        }
    }
}
