package com.gamescrcpy.server.wrappers;

import android.annotation.SuppressLint;
import android.os.Build;
import android.os.IBinder;
import android.system.Os;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.List;

// The display handles the SurfaceControl calls need. Kept in one place because the power mode, the
// brightness override and anything added later must all reach the same physical display, and the two
// shapes of the API (built-in display before 29, per-display tokens after) are the part that differs
// between phones.
final class DisplayTokens {

    private DisplayTokens() {
    }

    interface Tokens {
        List<IBinder> get() throws ReflectiveOperationException;
    }

    static Tokens forSurfaceControl(Class<?> surfaceControl) throws ReflectiveOperationException {
        if (Build.VERSION.SDK_INT < 29) {
            final Method builtIn = surfaceControl.getMethod("getBuiltInDisplay", int.class);
            return () -> List.of((IBinder) builtIn.invoke(null, 0));
        }
        if (Build.VERSION.SDK_INT >= 34 && "honor".equalsIgnoreCase(Build.BRAND)) {
            try {
                final Method internal = surfaceControl.getMethod("getInternalDisplayToken");
                return () -> List.of((IBinder) internal.invoke(null));
            } catch (NoSuchMethodException e) {
                // Falls through to the per-display ids, which is what the rest of the range uses.
            }
        }
        Method ids;
        Method token;
        try {
            ids = surfaceControl.getMethod("getPhysicalDisplayIds");
            token = surfaceControl.getMethod("getPhysicalDisplayToken", long.class);
        } catch (NoSuchMethodException e) {
            if (Build.VERSION.SDK_INT < 34) {
                throw e;
            }
            final Class<?> displayControl = displayControl();
            ids = displayControl.getMethod("getPhysicalDisplayIds");
            token = displayControl.getMethod("getPhysicalDisplayToken", long.class);
        }
        final Method idsMethod = ids;
        final Method tokenMethod = token;
        return () -> {
            final List<IBinder> result = new ArrayList<>();
            for (long id : (long[]) idsMethod.invoke(null)) {
                result.add((IBinder) tokenMethod.invoke(null, id));
            }
            return result;
        };
    }

    @SuppressLint({"PrivateApi", "DiscouragedPrivateApi", "SoonBlockedPrivateApi", "BlockedPrivateApi"})
    private static Class<?> displayControl() throws ReflectiveOperationException {
        final Method createClassLoader = Class.forName("com.android.internal.os.ClassLoaderFactory").getDeclaredMethod(
                "createClassLoader", String.class, String.class, String.class, ClassLoader.class, int.class,
                boolean.class, String.class);
        final ClassLoader loader = (ClassLoader) createClassLoader.invoke(null, Os.getenv("SYSTEMSERVERCLASSPATH"), null,
                null, ClassLoader.getSystemClassLoader(), 0, true, null);
        final Class<?> displayControl = loader.loadClass("com.android.server.display.DisplayControl");
        final Method loadLibrary = Runtime.class.getDeclaredMethod("loadLibrary0", Class.class, String.class);
        loadLibrary.setAccessible(true);
        loadLibrary.invoke(Runtime.getRuntime(), displayControl, "android_servers");
        return displayControl;
    }
}
