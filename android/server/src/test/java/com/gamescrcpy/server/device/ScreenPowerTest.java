package com.gamescrcpy.server.device;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

import com.gamescrcpy.server.wrappers.PlatformException;
import java.util.ArrayList;
import java.util.List;
import org.junit.jupiter.api.Test;

class ScreenPowerTest {

    // Records what the screen was asked to do, in order, because the order is the fix: the display
    // has to be powered before a backlight can be dimmed on it.
    private static final class Calls {
        final List<String> calls = new ArrayList<>();
    }

    private static final class FakePower implements ScreenPower.Power {
        private final Calls calls;
        boolean refuse;

        FakePower(Calls calls) {
            this.calls = calls;
        }

        @Override
        public void set(boolean on) throws PlatformException {
            if (refuse) {
                throw new PlatformException("refused");
            }
            calls.calls.add(on ? "power:on" : "power:off");
        }
    }

    private static final class FakeBrightness implements ScreenPower.Brightness {
        private final Calls calls;
        boolean refuse;

        FakeBrightness(Calls calls) {
            this.calls = calls;
        }

        @Override
        public void set(float value) throws PlatformException {
            if (refuse) {
                throw new PlatformException("refused");
            }
            calls.calls.add("brightness:" + value);
        }
    }

    private static final class FakeScreen implements ScreenPower.Interactive {
        boolean on = true;

        @Override
        public boolean get() {
            return on;
        }
    }

    @Test
    void darkeningTheBacklightLeavesTheDisplayPowered() throws PlatformException {
        final Calls calls = new Calls();
        final FakeScreen screen = new FakeScreen();
        final ScreenPower power = new ScreenPower(new FakePower(calls), new FakeBrightness(calls), screen);

        power.set(false);

        // The one assertion this whole change is about: no power mode change, so Android never
        // learns the display went off and never treats the next touch as the one that wakes it.
        // The value is 0 because that is how this layer spells "as dark as it goes"; the floor that
        // keeps the panel a display rather than an off screen lives in DisplayBrightness (clamp),
        // which DisplayBrightnessTest pins down.
        assertEquals(List.of("brightness:0.0"), calls.calls);
    }

    @Test
    void aPhoneThatFellAsleepIsPoweredBeforeItsBacklightIsDimmed() throws PlatformException {
        final Calls calls = new Calls();
        final FakeScreen screen = new FakeScreen();
        screen.on = false;
        final ScreenPower power = new ScreenPower(new FakePower(calls), new FakeBrightness(calls), screen);

        power.set(false);

        assertEquals(List.of("power:on", "brightness:0.0"), calls.calls);
    }

    @Test
    void withoutABacklightTheDisplayIsStillTurnedOff() throws PlatformException {
        final Calls calls = new Calls();
        final ScreenPower power = new ScreenPower(new FakePower(calls), null, new FakeScreen());

        power.set(false);

        assertEquals(List.of("power:off"), calls.calls);
    }

    @Test
    void aRefusedBacklightFallsBackToTheDisplayPowerMode() throws PlatformException {
        final Calls calls = new Calls();
        final FakeBrightness brightness = new FakeBrightness(calls);
        brightness.refuse = true;
        final ScreenPower power = new ScreenPower(new FakePower(calls), brightness, new FakeScreen());

        power.set(false);

        assertEquals(List.of("power:off"), calls.calls);
    }

    @Test
    void lightingItAgainGivesTheBacklightBack() throws PlatformException {
        final Calls calls = new Calls();
        final FakeScreen screen = new FakeScreen();
        final ScreenPower power = new ScreenPower(new FakePower(calls), new FakeBrightness(calls), screen);

        power.set(false);
        calls.calls.clear();
        power.set(true);

        // -1 hands the backlight to the system's own policy; the display was never powered down, so
        // there is nothing to power back up.
        assertEquals(List.of("brightness:-1.0"), calls.calls);
    }

    @Test
    void aPhoneThatSleptWhileThePictureWasDarkIsWokenByLightingIt() throws PlatformException {
        final Calls calls = new Calls();
        final FakeScreen screen = new FakeScreen();
        final ScreenPower power = new ScreenPower(new FakePower(calls), new FakeBrightness(calls), screen);

        power.set(false);
        calls.calls.clear();
        screen.on = false;
        power.set(true);

        assertEquals(List.of("brightness:-1.0", "power:on"), calls.calls);
    }

    @Test
    void theFallbackPathPowersTheDisplayBackUp() throws PlatformException {
        final Calls calls = new Calls();
        final ScreenPower power = new ScreenPower(new FakePower(calls), null, new FakeScreen());

        power.set(false);
        calls.calls.clear();
        power.set(true);

        assertEquals(List.of("power:on"), calls.calls);
    }

    @Test
    void restoreOnlyUndoesSomethingThatWasDone() throws PlatformException {
        final Calls calls = new Calls();
        final ScreenPower power = new ScreenPower(new FakePower(calls), new FakeBrightness(calls), new FakeScreen());

        power.restore();
        assertTrue(calls.calls.isEmpty());

        power.set(false);
        calls.calls.clear();
        power.restore();
        assertEquals(List.of("brightness:-1.0"), calls.calls);

        // Restoring twice must not take the backlight away from the person a second time.
        calls.calls.clear();
        power.restore();
        assertTrue(calls.calls.isEmpty());
    }

    @Test
    void aScreenThatCannotBeGivenBackIsNotFatal() throws PlatformException {
        final Calls calls = new Calls();
        final FakeBrightness brightness = new FakeBrightness(calls);
        final ScreenPower power = new ScreenPower(new FakePower(calls), brightness, new FakeScreen());

        power.set(false);
        brightness.refuse = true;

        // A session ending must not throw because the phone changed its mind about the backlight.
        power.restore();
    }

    @Test
    void aFailedPowerOffIsReported() {
        final Calls calls = new Calls();
        final FakePower hardware = new FakePower(calls);
        hardware.refuse = true;
        final ScreenPower power = new ScreenPower(hardware, null, new FakeScreen());

        assertThrows(PlatformException.class, () -> power.set(false));
    }
}
