package com.gamescrcpy.server.wrappers;

// Reads and changes the phone's own media volume. The computer uses this while it leaves the sound
// on the phone, so its volume slider shows the phone's percentage instead of guessing with volume
// keys: the phone's volume steps are its own (often 15 or 25), so a round trip through key presses
// never knows which percentage the phone landed on.
public interface MediaVolume {

    // The media volume as a percentage (0-100), or -1 when it cannot be read.
    int readPercent();

    // Sets the media volume as close to `percent` as the phone's steps allow and returns the
    // percentage it actually landed on.
    int setPercent(int percent) throws PlatformException;

    // The stream whose volume the computer changes: AudioManager.STREAM_MUSIC, spelled out so the
    // pure arithmetic here can be tested without the Android framework.
    int STREAM_MUSIC = 3;

    // The percentage shown for a step of a phone whose volume takes `max` steps.
    static int percentOf(int index, int max) {
        if (index < 0 || max <= 0) {
            return -1;
        }
        final int bounded = Math.min(index, max);
        return (int) Math.min(100, (bounded * 100L + max / 2) / max);
    }

    // The nearest step for a percentage; 0-100 outside that range is clamped.
    static int indexOf(int percent, int max) {
        if (max <= 0) {
            return 0;
        }
        final int bounded = Math.max(0, Math.min(100, percent));
        return (int) Math.min(max, (bounded * (long) max + 50) / 100);
    }
}
