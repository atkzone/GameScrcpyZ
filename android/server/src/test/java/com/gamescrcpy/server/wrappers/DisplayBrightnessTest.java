package com.gamescrcpy.server.wrappers;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertTrue;

import org.junit.jupiter.api.Test;

// How dark "dark" may be. The one value that must never reach the panel is zero: a display at zero
// nits counts as off to the compositor, which then stops composing it -- the mirror freezes while the
// phone keeps working (ColorOS 17, OnePlus 15).
class DisplayBrightnessTest {

    @Test
    void zeroIsLiftedToTheFloor() {
        assertEquals(DisplayBrightness.DARKEST, DisplayBrightness.clamp(0f));
        assertTrue(DisplayBrightness.DARKEST > 0f, "the floor has to be a lit panel, not a dark one");
    }

    @Test
    void anythingDimIsLiftedToTheFloorAsWell() {
        assertEquals(DisplayBrightness.DARKEST, DisplayBrightness.clamp(0.001f));
        assertEquals(DisplayBrightness.DARKEST, DisplayBrightness.clamp(DisplayBrightness.DARKEST / 2f));
    }

    @Test
    void aNormalLevelIsPassedThrough() {
        assertEquals(0.5f, DisplayBrightness.clamp(0.5f));
    }

    @Test
    void theBacklightIsHandedBackWithMinusOne() {
        assertEquals(-1f, DisplayBrightness.clamp(-1f));
        // Anything negative means the same thing: the system's own policy decides again.
        assertEquals(-1f, DisplayBrightness.clamp(-0.25f));
    }

    @Test
    void aboveFullScaleIsPulledBack() {
        assertEquals(1f, DisplayBrightness.clamp(3f));
    }
}
