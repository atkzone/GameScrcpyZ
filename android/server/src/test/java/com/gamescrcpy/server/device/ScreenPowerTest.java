package com.gamescrcpy.server.device;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

import com.gamescrcpy.server.wrappers.PlatformException;
import java.util.ArrayList;
import java.util.List;
import org.junit.jupiter.api.Test;

class ScreenPowerTest {

    // Records what the screen was asked to do, in order, because the order is the fix: a display
    // that dozed on its own has to be powered before its panel can be darkened, and a dark panel
    // must never cost the next touch or key.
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

    private static final class FakeScreen implements ScreenPower.Interactive {
        boolean on = true;

        @Override
        public boolean get() {
            return on;
        }
    }

    @Test
    void turningTheScreenOffTurnsThePanelOff() throws PlatformException {
        final Calls calls = new Calls();
        final ScreenPower power = new ScreenPower(new FakePower(calls), new FakeScreen());

        power.set(false);

        // The one assertion this whole change is about: only the panel power mode goes off. The
        // device is left awake (kept that way by PowerState.userActivity from the session), so the
        // input policy never treats the next touch or key as the one that wakes the phone.
        assertEquals(List.of("power:off"), calls.calls);
    }

    @Test
    void aPhoneThatFellAsleepIsPoweredBeforeItsPanelIsDarkened() throws PlatformException {
        final Calls calls = new Calls();
        final FakeScreen screen = new FakeScreen();
        screen.on = false;
        final ScreenPower power = new ScreenPower(new FakePower(calls), screen);

        power.set(false);

        assertEquals(List.of("power:on", "power:off"), calls.calls);
    }

    @Test
    void lightingItAgainPowersThePanelBackOn() throws PlatformException {
        final Calls calls = new Calls();
        final ScreenPower power = new ScreenPower(new FakePower(calls), new FakeScreen());

        power.set(false);
        calls.calls.clear();
        power.set(true);

        assertEquals(List.of("power:on"), calls.calls);
    }

    @Test
    void lightingAnAlreadyLitScreenDoesNothing() throws PlatformException {
        final Calls calls = new Calls();
        final ScreenPower power = new ScreenPower(new FakePower(calls), new FakeScreen());

        power.set(true);

        assertTrue(calls.calls.isEmpty());
    }

    @Test
    void restoreOnlyUndoesSomethingThatWasDone() throws PlatformException {
        final Calls calls = new Calls();
        final ScreenPower power = new ScreenPower(new FakePower(calls), new FakeScreen());

        power.restore();
        assertTrue(calls.calls.isEmpty());

        power.set(false);
        calls.calls.clear();
        power.restore();
        assertEquals(List.of("power:on"), calls.calls);

        // Restoring twice must not power the screen a second time.
        calls.calls.clear();
        power.restore();
        assertTrue(calls.calls.isEmpty());
    }

    @Test
    void aScreenThatCannotBeGivenBackIsNotFatal() throws PlatformException {
        final Calls calls = new Calls();
        final FakePower hardware = new FakePower(calls);
        final ScreenPower power = new ScreenPower(hardware, new FakeScreen());

        power.set(false);
        hardware.refuse = true;

        // A session ending must not throw because the phone changed its mind about the panel.
        power.restore();
    }

    @Test
    void aFailedPowerOffIsReported() {
        final Calls calls = new Calls();
        final FakePower hardware = new FakePower(calls);
        hardware.refuse = true;
        final ScreenPower power = new ScreenPower(hardware, new FakeScreen());

        assertThrows(PlatformException.class, () -> power.set(false));
    }
}
