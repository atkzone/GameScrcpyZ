package com.gamescrcpy.server.wrappers;

import android.annotation.SuppressLint;
import android.app.ActivityManager;
import android.app.ActivityOptions;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.drawable.Drawable;
import android.os.Build;
import android.os.Bundle;
import android.os.IBinder;
import android.os.IInterface;
import com.gamescrcpy.protocol.Enums.ErrorCode;
import com.gamescrcpy.server.Log;
import com.gamescrcpy.server.device.AppService;
import com.gamescrcpy.server.device.ForegroundTracker;
import java.io.ByteArrayOutputStream;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

public final class Apps implements AppService.Platform {

    private static final int kMaxIconSize = 128;

    private static final int USER_CURRENT = -2;
    private static final int INCLUDE_DISABLED =
            PackageManager.MATCH_DISABLED_COMPONENTS | PackageManager.MATCH_DISABLED_UNTIL_USED_COMPONENTS;
    private final PackageManager packages;
    private final IInterface activities;
    private final Method startActivity;
    private final Method forceStop;

    private Apps(PackageManager packages, IInterface activities, Method startActivity, Method forceStop) {
        this.packages = packages;
        this.activities = activities;
        this.startActivity = startActivity;
        this.forceStop = forceStop;
    }

    public static Apps create() throws PlatformException {
        final Context context = ProcessEnvironment.context();
        if (context == null) {
            throw new PlatformException("no context to reach the package manager");
        }
        final PackageManager packages = context.getPackageManager();
        if (packages == null) {
            throw new PlatformException("the package manager is unavailable");
        }
        final IInterface activities = SystemServices.get("activity", "android.app.IActivityManager");
        try {
            final Method start = activities.getClass().getMethod("startActivityAsUser",
                    Class.forName("android.app.IApplicationThread"), String.class, Intent.class, String.class,
                    IBinder.class, String.class, int.class, int.class, Class.forName("android.app.ProfilerInfo"),
                    Bundle.class, int.class);
            final Method stop = activities.getClass().getMethod("forceStopPackage", String.class, int.class);
            return new Apps(packages, activities, start, stop);
        } catch (ReflectiveOperationException | RuntimeException e) {
            throw new PlatformException("apps cannot be started from the shell", e);
        }
    }

    @Override
    @SuppressWarnings("deprecation")
    @SuppressLint("QueryPermissionsNeeded")
    public List<AppService.App> launchable(boolean includeSystem) throws AppService.Failure {
        try {
            final Set<String> launchers = new HashSet<>();
            entries(launchers, Intent.CATEGORY_LAUNCHER);
            entries(launchers, Intent.CATEGORY_LEANBACK_LAUNCHER);
            final List<AppService.App> apps = new ArrayList<>();
            for (PackageInfo info : packages.getInstalledPackages(INCLUDE_DISABLED)) {
                final ApplicationInfo application = info.applicationInfo;
                if (application == null || !launchers.contains(info.packageName)) {
                    continue;
                }
                final boolean system = (application.flags & ApplicationInfo.FLAG_SYSTEM) != 0;
                if (system && !includeSystem) {
                    continue;
                }
                final boolean game = ForegroundTracker.isGame(application.category, application.flags);
                apps.add(new AppService.App(info.packageName, String.valueOf(application.loadLabel(packages)),
                        info.getLongVersionCode(), system, application.enabled, game));
            }
            return apps;
        } catch (RuntimeException e) {
            throw new AppService.Failure(ErrorCode.INTERNAL_ERROR, "cannot list the apps: " + e, e);
        }
    }

    @Override
    public byte[] icon(String packageName, int sizePx) throws AppService.Failure {
        // Never draw on a canvas larger than the client ever asks for: a huge bitmap is one more way
        // to fail natively, and the protocol allows up to 512.
        final int size = Math.max(1, Math.min(kMaxIconSize, sizePx));
        final Drawable source;
        try {
            source = packages.getApplicationIcon(packageName);
        } catch (PackageManager.NameNotFoundException e) {
            throw new AppService.Failure(ErrorCode.NOT_FOUND, packageName + " is not installed", e);
        }
        // Some ColorOS 17 icons crash the renderer natively (SIGSEGV) when drawn from the package
        // manager's shared instance. Take an independent copy and let the garbage collector reclaim
        // the bitmap instead of recycling it by hand: recycling under a live Canvas/Drawable has
        // been seen to crash native graphics code on a OnePlus 15. The copy itself is made inside the
        // same guard as the draw, so a bad drawable state cannot escape as an unwrapped exception.
        final Drawable icon;
        try {
            icon = source.getConstantState() == null ? source : source.getConstantState().newDrawable();
            Log.d("icon: drawing " + packageName + " at " + size + "px");
            final Bitmap bitmap = Bitmap.createBitmap(size, size, Bitmap.Config.ARGB_8888);
            final Canvas canvas = new Canvas(bitmap);
            icon.setBounds(0, 0, size, size);
            icon.draw(canvas);
            final ByteArrayOutputStream png = new ByteArrayOutputStream();
            final boolean written = bitmap.compress(Bitmap.CompressFormat.PNG, 100, png);
            if (!written) {
                throw new AppService.Failure(ErrorCode.INTERNAL_ERROR, "the icon of " + packageName
                        + " could not be encoded");
            }
            return png.toByteArray();
        } catch (Throwable t) {
            throw new AppService.Failure(ErrorCode.INTERNAL_ERROR, "cannot draw the icon of " + packageName + ": "
                    + t, t);
        }
    }

    @Override
    @SuppressLint("QueryPermissionsNeeded")
    public void start(String packageName, int displayId, boolean stopFirst) throws AppService.Failure {
        Intent intent = packages.getLaunchIntentForPackage(packageName);
        if (intent == null) {
            intent = packages.getLeanbackLaunchIntentForPackage(packageName);
        }
        if (intent == null) {
            throw new AppService.Failure(ErrorCode.NOT_FOUND, notLaunchable(packageName));
        }
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        final ActivityOptions options = ActivityOptions.makeBasic();
        options.setLaunchDisplayId(displayId);
        final int result;
        try {
            if (stopFirst) {
                forceStop.invoke(activities, packageName, USER_CURRENT);
            }
            result = (int) startActivity.invoke(activities, null, ProcessEnvironment.SHELL_PACKAGE, intent, null, null,
                    null, 0, 0, null, options.toBundle(), USER_CURRENT);
        } catch (InvocationTargetException e) {
            throw new AppService.Failure(ErrorCode.INTERNAL_ERROR, "the system refused to start " + packageName + ": "
                    + e.getCause(), e);
        } catch (ReflectiveOperationException | RuntimeException e) {
            throw new AppService.Failure(ErrorCode.INTERNAL_ERROR, "cannot start " + packageName + ": " + e, e);
        }
        if (result < 0) {
            throw new AppService.Failure(ErrorCode.INTERNAL_ERROR, "the system refused to start " + packageName
                    + " (result " + result + ")");
        }
        logLanding(packageName, displayId);
    }

    // Which display the launch really landed on. The system accepting a start only means it took the
    // request: an app already running on the phone's own screen is usually brought to the front
    // there, and the display this client made stays on its desktop. Naming which of the two happened
    // is what turns "an empty desktop" into a cause worth fixing.
    @SuppressWarnings("deprecation")
    private void logLanding(String packageName, int displayId) {
        final Context context = ProcessEnvironment.context();
        if (context == null) {
            return;
        }
        try {
            final ActivityManager manager = context.getSystemService(ActivityManager.class);
            final List<ActivityManager.RunningTaskInfo> tasks = manager == null ? null : manager.getRunningTasks(32);
            if (tasks == null) {
                return;
            }
            final Field where = Build.VERSION.SDK_INT >= 29
                    ? Class.forName("android.app.TaskInfo").getField("displayId") : null;
            String top = "nothing";
            for (ActivityManager.RunningTaskInfo task : tasks) {
                if ((where == null ? 0 : where.getInt(task)) != displayId) {
                    continue;
                }
                final String shown = task.topActivity == null ? "" : task.topActivity.getPackageName();
                if (packageName.equals(shown)) {
                    Log.i("launch of " + packageName + " landed on display " + displayId);
                    return;
                }
                top = shown.isEmpty() ? "an empty task" : shown;
                break;
            }
            Log.w("launch of " + packageName + " landed elsewhere: display " + displayId + " shows " + top);
        } catch (ReflectiveOperationException | RuntimeException e) {
            Log.d("cannot tell where " + packageName + " landed: " + e);
        }
    }

    // Why there is no entry to start from: the package may not be installed at all, or it may be
    // switched off here (the list deliberately includes disabled packages so they can be enabled).
    private String notLaunchable(String packageName) {
        try {
            final ApplicationInfo application = packages.getApplicationInfo(packageName, INCLUDE_DISABLED);
            return AppService.notLaunchableMessage(packageName, true, application.enabled);
        } catch (PackageManager.NameNotFoundException e) {
            return AppService.notLaunchableMessage(packageName, false, false);
        }
    }

    @SuppressWarnings("deprecation")
    @SuppressLint("QueryPermissionsNeeded")
    private void entries(Set<String> into, String category) {        final Intent launcher = new Intent(Intent.ACTION_MAIN).addCategory(category);
        for (ResolveInfo resolved : packages.queryIntentActivities(launcher, INCLUDE_DISABLED)) {
            if (resolved.activityInfo != null) {
                into.add(resolved.activityInfo.packageName);
            }
        }
    }
}
