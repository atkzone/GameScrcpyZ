package com.gamescrcpy.server.wrappers;

import android.content.ClipData;
import android.content.ClipDescription;
import android.content.ClipboardManager;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.provider.MediaStore;
import android.os.Handler;
import android.os.Looper;
import android.os.PersistableBundle;
import com.gamescrcpy.server.Log;
import com.gamescrcpy.server.device.ClipboardSync;
import java.lang.reflect.Constructor;

public final class Clipboard implements ClipboardSync.Store {

    private static final String LABEL = "GameScrcpy";

    private final ClipboardManager manager;
    private volatile boolean transientText;

    private Clipboard(ClipboardManager manager) {
        this.manager = manager;
    }

    public static Clipboard create() throws PlatformException {
        final Context context = ProcessEnvironment.context();
        if (context == null) {
            throw new PlatformException("no shell context for the clipboard");
        }
        try {
            final Constructor<ClipboardManager> constructor = ClipboardManager.class.getDeclaredConstructor(
                    Context.class, Handler.class);
            constructor.setAccessible(true);
            return new Clipboard(constructor.newInstance(context, new Handler(Looper.getMainLooper())));
        } catch (ReflectiveOperationException | RuntimeException e) {
            throw new PlatformException("the clipboard is unavailable", e);
        }
    }

    public ClipData get() {
        return manager.getPrimaryClip();
    }

    @Override
    public String text() {
        final ClipData clip = manager.getPrimaryClip();
        if (clip == null || clip.getItemCount() == 0) {
            return null;
        }
        final CharSequence text = clip.getItemAt(0).getText();
        return text == null ? null : text.toString();
    }

    @Override
    public void setText(String text) {
        manager.setPrimaryClip(remote(ClipData.newPlainText(LABEL, text)));
    }

    public void restore(ClipData saved) {
        if (saved == null) {
            manager.clearPrimaryClip();
        } else {
            manager.setPrimaryClip(remote(saved));
        }
    }

    public void holdTransientText(boolean holding) {
        transientText = holding;
    }

    @Override
    public boolean holdsTransientText() {
        return transientText;
    }

    @Override
    public void addListener(Runnable changed) {
        manager.addPrimaryClipChangedListener(changed::run);
    }

    // The clipboard of a phone can hold a picture or a file rather than words: the gallery's "copy"
    // puts the picture there as a content URI. The client needs the file itself, so the URI is turned
    // back into the path the file sits at. Anything the media store cannot name a path for is left
    // alone rather than guessed at.
    @Override
    public ClipboardSync.Attachment attachment() {
        final ClipData clip = manager.getPrimaryClip();
        if (clip == null || clip.getItemCount() == 0) {
            return null;
        }
        final Uri uri = clip.getItemAt(0).getUri();
        if (uri == null) {
            return null;
        }
        final String path = pathOf(uri);
        if (path == null || path.isEmpty()) {
            return null;
        }
        final String mime = description(clip);
        String name = lastSegment(path);
        try {
            final String shown = displayName(uri);
            if (shown != null && !shown.isEmpty()) {
                name = shown;
            }
        } catch (RuntimeException ignored) {
        }
        return new ClipboardSync.Attachment(name, mime, path);
    }

    private static String description(ClipData clip) {
        final ClipDescription description = clip.getDescription();
        if (description == null || description.getMimeTypeCount() == 0) {
            return "";
        }
        final String mime = description.getMimeType(0);
        return mime == null ? "" : mime;
    }

    private static String pathOf(Uri uri) {
        final String scheme = uri.getScheme();
        if ("file".equals(scheme)) {
            return uri.getPath();
        }
        if (!"content".equals(scheme)) {
            return null;
        }
        final Context context = ProcessEnvironment.context();
        if (context == null) {
            return null;
        }
        try (Cursor cursor = context.getContentResolver().query(uri,
                new String[]{MediaStore.MediaColumns.DATA}, null, null, null)) {
            if (cursor == null || !cursor.moveToFirst()) {
                return null;
            }
            return cursor.getString(0);
        } catch (RuntimeException e) {
            Log.d("the clipboard's file has no path: " + e);
            return null;
        }
    }

    private static String displayName(Uri uri) {
        final Context context = ProcessEnvironment.context();
        if (context == null) {
            return null;
        }
        try (Cursor cursor = context.getContentResolver().query(uri,
                new String[]{MediaStore.MediaColumns.DISPLAY_NAME}, null, null, null)) {
            if (cursor == null || !cursor.moveToFirst()) {
                return null;
            }
            return cursor.getString(0);
        } catch (RuntimeException e) {
            return null;
        }
    }

    private static String lastSegment(String path) {
        final int slash = Math.max(path.lastIndexOf('/'), path.lastIndexOf('\\'));
        return slash >= 0 && slash + 1 < path.length() ? path.substring(slash + 1) : path;
    }

    private static ClipData remote(ClipData clip) {
        if (Build.VERSION.SDK_INT >= 34) {
            final PersistableBundle extras = new PersistableBundle();
            extras.putBoolean(ClipDescription.EXTRA_IS_REMOTE_DEVICE, true);
            clip.getDescription().setExtras(extras);
        }
        return clip;
    }
}
