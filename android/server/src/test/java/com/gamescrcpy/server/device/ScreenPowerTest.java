package com.gamescrcpy.server.device;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

import com.gamescrcpy.server.wrappers.Backlight;
import com.gamescrcpy.server.wrappers.PlatformException;
import java.util.ArrayList;
import java.util.List;
import org.junit.jupiter.api.Test;

class ScreenPowerTest {

    // Records what the screen was asked to do, in order, because the order is the fix: dimming the
    // backlight keeps the display's power mode normal, so the compositor keeps composing and the
    // stream never freezes on Android 15+ (ColorOS 17 included).
    private static final class Calls {
        final List<String> calls = new ArrayList<>();
    }

    private static final class FakeBacklight implements Backlight {
        private final Calls calls;
        boolean refuse;

        FakeBacklight(Calls calls) {
            this.calls = calls;
        }

        @Override
        public void dim() throws PlatformException {
            if (refuse) {
                throw new PlatformException("refused");
            }
            calls.calls.add("dim");
        }

        @Override
        public void restore() {
            calls.calls.add("restore");
        }
    }

    @Test
    void turningTheScreenOffDimsTheBacklight() throws PlatformException {
        final Calls calls = new Calls();
        final ScreenPower power = new ScreenPower(new FakeBacklight(calls));

        power.set(false);

        // The one assertion this whole change is about: only the backlight is dimmed. The display
        // power mode is left alone, so SurfaceFlinger keeps producing frames and the mirror keeps
        // refreshing while the phone works.
        assertEquals(List.of("dim"), calls.calls);
    }

    @Test
    void lightingItAgainRestoresTheBacklight() throws PlatformException {
        final Calls calls = new Calls();
        final ScreenPower power = new ScreenPower(new FakeBacklight(calls));

        power.set(false);
        calls.calls.clear();
        power.set(true);

        assertEquals(List.of("restore"), calls.calls);
    }

    @Test
    void lightingAnAlreadyLitScreenDoesNothing() throws PlatformException {
        final Calls calls = new Calls();
        final ScreenPower power = new ScreenPower(new FakeBacklight(calls));

        power.set(true);

        assertTrue(calls.calls.isEmpty());
    }

    @Test
    void dimmingTwiceDimsOnce() throws PlatformException {
        final Calls calls = new Calls();
        final ScreenPower power = new ScreenPower(new FakeBacklight(calls));

        power.set(false);
        power.set(false);

        assertEquals(List.of("dim"), calls.calls);
    }

    @Test
    void restoreOnlyUndoesSomethingThatWasDone() throws PlatformException {
        final Calls calls = new Calls();
        final ScreenPower power = new ScreenPower(new FakeBacklight(calls));

        power.restore();
        assertTrue(calls.calls.isEmpty());

        power.set(false);
        calls.calls.clear();
        power.restore();
        assertEquals(List.of("restore"), calls.calls);

        // Restoring twice must not restore the brightness a second time.
        calls.calls.clear();
        power.restore();
        assertTrue(calls.calls.isEmpty());
    }

    @Test
    void aBacklightThatCannotBeGivenBackIsNotFatal() throws PlatformException {
        final Calls calls = new Calls();
        final FakeBacklight backlight = new FakeBacklight(calls);
        final ScreenPower power = new ScreenPower(backlight);

        power.set(false);
        backlight.refuse = true;

        // A session ending must not throw because the phone changed its mind about the brightness.
        power.restore();
    }

    @Test
    void aFailedDimIsReported() {
        final Calls calls = new Calls();
        final FakeBacklight backlight = new FakeBacklight(calls);
        backlight.refuse = true;
        final ScreenPower power = new ScreenPower(backlight);

        assertThrows(PlatformException.class, () -> power.set(false));
    }
}
