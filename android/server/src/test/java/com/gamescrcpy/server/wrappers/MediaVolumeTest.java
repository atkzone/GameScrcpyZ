package com.gamescrcpy.server.wrappers;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertThrows;

import org.junit.jupiter.api.Test;

class MediaVolumeTest {

    @Test
    void aStepIsShownAsTheNearestPercentage() {
        assertEquals(0, MediaVolume.percentOf(0, 15));
        assertEquals(7, MediaVolume.percentOf(1, 15));
        assertEquals(47, MediaVolume.percentOf(7, 15));
        assertEquals(100, MediaVolume.percentOf(15, 15));
        assertEquals(100, MediaVolume.percentOf(20, 15));
        assertEquals(20, MediaVolume.percentOf(5, 25));
        assertEquals(48, MediaVolume.percentOf(12, 25));
        assertEquals(50, MediaVolume.percentOf(1, 2));
        assertEquals(-1, MediaVolume.percentOf(-1, 15));
        assertEquals(-1, MediaVolume.percentOf(3, 0));
        assertEquals(-1, MediaVolume.percentOf(3, -2));
    }

    @Test
    void aPercentageBecomesTheNearestStep() {
        assertEquals(0, MediaVolume.indexOf(0, 15));
        assertEquals(8, MediaVolume.indexOf(50, 15));
        assertEquals(7, MediaVolume.indexOf(47, 15));
        assertEquals(15, MediaVolume.indexOf(100, 15));
        assertEquals(15, MediaVolume.indexOf(120, 15));
        assertEquals(0, MediaVolume.indexOf(-5, 15));
        assertEquals(13, MediaVolume.indexOf(50, 25));
        assertEquals(0, MediaVolume.indexOf(50, 0));
    }

    @Test
    void theSetCallFillsWhateverSignatureThePlatformHas() throws PlatformException {
        assertArrayEquals(new Object[] {3, 9, "com.android.shell", 0},
                AudioServiceVolume.arguments(new Class<?>[] {int.class, int.class, String.class, int.class}, 9,
                        "com.android.shell"));
        assertArrayEquals(new Object[] {3, 9, "com.android.shell", null, 0},
                AudioServiceVolume.arguments(
                        new Class<?>[] {int.class, int.class, String.class, String.class, int.class}, 9,
                        "com.android.shell"));
        assertArrayEquals(new Object[] {3, 9, "com.android.shell", null, 0, null},
                AudioServiceVolume.arguments(
                        new Class<?>[] {int.class, int.class, String.class, String.class, int.class, String.class}, 9,
                        "com.android.shell"));
        assertThrows(PlatformException.class,
                () -> AudioServiceVolume.arguments(new Class<?>[] {int.class}, 9, "com.android.shell"));
    }
}
