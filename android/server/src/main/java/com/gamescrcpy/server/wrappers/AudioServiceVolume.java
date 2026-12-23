package com.gamescrcpy.server.wrappers;

import android.os.IInterface;
import com.gamescrcpy.server.Log;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;

// The phone's media volume through the audio service binder, the same way the other wrappers reach
// system services. The AIDL signatures of getStreamVolume / getStreamMaxVolume / setStreamVolume
// gain parameters across Android releases, so nothing is spelled out by version: the proxy class
// the running platform generated has exactly one method of each name, and the arguments are filled
// in from the parameter types (see arguments()).
public final class AudioServiceVolume implements MediaVolume {

    private static final String CALLING_PACKAGE = "com.android.shell";

    private final IInterface service;
    private final Method getStreamVolume;
    private final Method getStreamMaxVolume;
    private final Method setStreamVolume;
    private boolean warned;

    private AudioServiceVolume(IInterface service, Method getStreamVolume, Method getStreamMaxVolume,
                               Method setStreamVolume) {
        this.service = service;
        this.getStreamVolume = getStreamVolume;
        this.getStreamMaxVolume = getStreamMaxVolume;
        this.setStreamVolume = setStreamVolume;
    }

    public static AudioServiceVolume create() throws PlatformException {
        final IInterface service = SystemServices.get("audio", "android.media.IAudioService");
        final Class<?> type = service.getClass();
        final Method get = find(type, "getStreamVolume", 1);
        final Method max = find(type, "getStreamMaxVolume", 1);
        final Method set = find(type, "setStreamVolume", 2);
        if (get == null || max == null || set == null) {
            throw new PlatformException("the audio service does not expose the stream volume");
        }
        return new AudioServiceVolume(service, get, max, set);
    }

    @Override
    public synchronized int readPercent() {
        try {
            final int index = (Integer) getStreamVolume.invoke(service, STREAM_MUSIC);
            final int max = (Integer) getStreamMaxVolume.invoke(service, STREAM_MUSIC);
            final int percent = MediaVolume.percentOf(index, max);
            if (percent < 0) {
                warn("the audio service reported volume " + index + " of " + max, null);
            }
            return percent;
        } catch (ReflectiveOperationException | RuntimeException e) {
            warn("the media volume cannot be read", e);
            return -1;
        }
    }

    @Override
    public synchronized int setPercent(int percent) throws PlatformException {
        final int max;
        try {
            max = (Integer) getStreamMaxVolume.invoke(service, STREAM_MUSIC);
        } catch (ReflectiveOperationException | RuntimeException e) {
            throw new PlatformException("the audio service refused to say how many volume steps there are", e);
        }
        if (max <= 0) {
            throw new PlatformException("the audio service reports no media volume steps");
        }
        final int index = MediaVolume.indexOf(percent, max);
        try {
            setStreamVolume.invoke(service, arguments(setStreamVolume.getParameterTypes(), index, CALLING_PACKAGE));
        } catch (InvocationTargetException e) {
            throw new PlatformException("the phone refused to change its volume: " + reason(e.getCause()), e.getCause());
        } catch (ReflectiveOperationException | RuntimeException e) {
            throw new PlatformException("the media volume cannot be changed", e);
        }
        final int landed = readPercent();
        return landed >= 0 ? landed : MediaVolume.percentOf(index, max);
    }

    // Fills the arguments of setStreamVolume for whatever signature this Android release has:
    // the first two ints are the stream and the step, later ints are flags and stay 0; the first
    // String is the calling package, any later ones (attribution tag, reason) stay null.
    static Object[] arguments(Class<?>[] types, int index, String callingPackage) throws PlatformException {
        final Object[] values = new Object[types.length];
        int ints = 0;
        int strings = 0;
        for (int i = 0; i < types.length; ++i) {
            final Class<?> type = types[i];
            if (type == int.class) {
                values[i] = ints == 0 ? STREAM_MUSIC : ints == 1 ? index : 0;
                ++ints;
            } else if (type == String.class) {
                values[i] = strings == 0 ? callingPackage : null;
                ++strings;
            } else if (type == boolean.class) {
                values[i] = false;
            } else if (!type.isPrimitive()) {
                values[i] = null;
            } else {
                throw new PlatformException("setStreamVolume takes an unexpected parameter " + type.getName());
            }
        }
        if (ints < 2) {
            throw new PlatformException("setStreamVolume takes fewer than two ints");
        }
        return values;
    }

    private static Method find(Class<?> type, String name, int leastInts) {
        for (Method method : type.getMethods()) {
            if (!method.getName().equals(name)) {
                continue;
            }
            int ints = 0;
            for (Class<?> parameter : method.getParameterTypes()) {
                if (parameter == int.class) {
                    ++ints;
                }
            }
            if (ints >= leastInts) {
                return method;
            }
        }
        return null;
    }

    private static String reason(Throwable cause) {
        return cause == null || cause.getMessage() == null ? "no reason given" : cause.getMessage();
    }

    private void warn(String message, Exception cause) {
        if (warned) {
            return;
        }
        warned = true;
        if (cause == null) {
            Log.w(message + "; the phone's own volume is not reported or changed");
        } else {
            Log.w(message + "; the phone's own volume is not reported or changed", cause);
        }
    }
}
