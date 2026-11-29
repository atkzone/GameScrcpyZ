package com.gamescrcpy.server.device;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

import com.gamescrcpy.server.wrappers.DisplaySwitch;
import com.gamescrcpy.server.wrappers.PlatformException;
import java.util.ArrayList;
import java.util.List;
import org.junit.jupiter.api.Test;

class ScreenPowerTest {

    // Records what the display was asked to do, in order, because the order is the fix: powering
    // the physical display off is the one call that actually darkens the screen on Android 15+
    // (ColorOS 17 included), where the brightness setting is ignored.
    private static final class Calls {
        final List<Boolean> calls = new ArrayList<>();
    }

    private static final class FakeDisplaySwitch implements DisplaySwitch {
        private final Calls calls;
        boolean refuse;

        FakeDisplaySwitch(Calls calls) {
            this.calls = calls;
        }

        @Override
        public void set(boolean on) throws PlatformException {
            if (refuse) {
                throw new PlatformException("refused");
            }
            calls.calls.add(on);
        }
    }

    @Test
    void turningTheScreenOffPowersTheDisplayOff() throws PlatformException {
        final Calls calls = new Calls();
        final ScreenPower power = new ScreenPower(new FakeDisplaySwitch(calls));

        power.set(false);

        assertEquals(List.of(false), calls.calls);
    }

    @Test
    void lightingItAgainPowersTheDisplayOn() throws PlatformException {
        final Calls calls = new Calls();
        final ScreenPower power = new ScreenPower(new FakeDisplaySwitch(calls));

        power.set(false);
        calls.calls.clear();
        power.set(true);

        assertEquals(List.of(true), calls.calls);
    }

    @Test
    void lightingAnAlreadyLitScreenDoesNothing() throws PlatformException {
        final Calls calls = new Calls();
        final ScreenPower power = new ScreenPower(new FakeDisplaySwitch(calls));

        power.set(true);

        assertTrue(calls.calls.isEmpty());
    }

    @Test
    void turningItOffTwicePowersItOffOnce() throws PlatformException {
        final Calls calls = new Calls();
        final ScreenPower power = new ScreenPower(new FakeDisplaySwitch(calls));

        power.set(false);
        power.set(false);

        assertEquals(List.of(false), calls.calls);
    }

    @Test
    void restoreOnlyUndoesSomethingThatWasDone() throws PlatformException {
        final Calls calls = new Calls();
        final ScreenPower power = new ScreenPower(new FakeDisplaySwitch(calls));

        power.restore();
        assertTrue(calls.calls.isEmpty());

        power.set(false);
        calls.calls.clear();
        power.restore();
        assertEquals(List.of(true), calls.calls);

        // Restoring twice must not power the display on a second time.
        calls.calls.clear();
        power.restore();
        assertTrue(calls.calls.isEmpty());
    }

    @Test
    void aDisplayThatCannotBeGivenBackIsNotFatal() throws PlatformException {
        final Calls calls = new Calls();
        final FakeDisplaySwitch display = new FakeDisplaySwitch(calls);
        final ScreenPower power = new ScreenPower(display);

        power.set(false);
        display.refuse = true;

        // A session ending must not throw because the phone refused to light back up.
        power.restore();
    }

    @Test
    void aFailedPowerOffIsReported() {
        final Calls calls = new Calls();
        final FakeDisplaySwitch display = new FakeDisplaySwitch(calls);
        display.refuse = true;
        final ScreenPower power = new ScreenPower(display);

        assertThrows(PlatformException.class, () -> power.set(false));
    }
}
