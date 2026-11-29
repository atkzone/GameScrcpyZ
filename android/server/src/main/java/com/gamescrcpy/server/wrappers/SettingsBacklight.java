package com.gamescrcpy.server.wrappers;

import com.gamescrcpy.server.Log;

// Dims the physical screen by writing the system brightness settings, instead of switching the
// display power mode off.
//
// On Android 15+ (and OEM builds such as ColorOS 17), turning the display power mode off makes the
// compositor stop producing frames, so the mirror freezes on the last picture while the phone keeps
// working. Lowering the brightness keeps the panel in its normal power mode, so SurfaceFlinger keeps
// composing and the encoder keeps getting frames. The screen is "off" to the eye (OLED at minimum
// brightness is effectively black) but the stream never stalls.
//
// The value is written through the settings provider as the shell user, exactly like
// `settings put system screen_brightness 0`, so it goes through the normal brightness policy rather
// than the reflection-only SurfaceControl override that Android 17's brightness loop ignores.
public final class SettingsBacklight implements Backlight {

    // The two settings reads and writes this needs, split out so that a fake can stand in for the
    // real content provider in tests. `SystemSettings` implements it.
    public interface Store {
        String getSystem(String name) throws PlatformException;

        void putSystem(String name, String value) throws PlatformException;
    }

    // 1 (of 255) reads as black to the eye but is never treated as "zero nits = display off", which
    // is what stops the compositor from producing frames.
    static final String BRIGHTNESS = "screen_brightness";
    static final String MODE = "screen_brightness_mode";
    static final String DIM = "1";

    private final Store settings;
    private String originalBrightness;
    private String originalMode;
    private boolean dimmed;

    public SettingsBacklight(Store settings) {
        this.settings = settings;
    }

    @Override
    public void dim() throws PlatformException {
        if (dimmed) {
            return;
        }
        originalBrightness = settings.getSystem(BRIGHTNESS);
        originalMode = settings.getSystem(MODE);
        // Manual mode first: automatic brightness would keep fighting the dimmed value and light the
        // screen back up on its own.
        settings.putSystem(MODE, "0");
        settings.putSystem(BRIGHTNESS, DIM);
        dimmed = true;
        Log.i("dimmed screen via settings: mode " + originalMode + "->0, brightness " + originalBrightness
                + "->" + DIM);
    }

    @Override
    public void restore() {
        if (!dimmed) {
            return;
        }
        dimmed = false;
        try {
            if (originalMode != null) {
                settings.putSystem(MODE, originalMode);
            }
            if (originalBrightness != null) {
                settings.putSystem(BRIGHTNESS, originalBrightness);
            }
        } catch (PlatformException e) {
            Log.w("cannot give the screen its brightness back", e);
        }
    }
}
