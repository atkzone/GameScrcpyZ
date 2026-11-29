package com.gamescrcpy.server.wrappers;

// A physical-display power switch, injected into ScreenPower so the on/off state machine can be
// tested without a phone. `on` lights the display, `off` darkens it.
public interface DisplaySwitch {
    void set(boolean on) throws PlatformException;
}
