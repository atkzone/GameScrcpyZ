package com.gamescrcpy.server.wrappers;

// Dims and restores the physical screen's backlight. `dim()` lowers it to a value that reads as
// black to the eye, `restore()` puts back whatever was there before. Both are what the session
// calls when the user turns the phone's screen "off" while mirroring and when it is given back.
public interface Backlight {

    void dim() throws PlatformException;

    void restore();
}
