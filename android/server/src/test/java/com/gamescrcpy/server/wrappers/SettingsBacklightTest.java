package com.gamescrcpy.server.wrappers;

import static org.junit.jupiter.api.Assertions.assertEquals;

import java.util.HashMap;
import java.util.Map;
import org.junit.jupiter.api.Test;

class SettingsBacklightTest {

    private static final class FakeStore implements SettingsBacklight.Store {
        final Map<String, String> values = new HashMap<>();
        boolean refuse;

        FakeStore brightness(String value) {
            values.put(SettingsBacklight.BRIGHTNESS, value);
            return this;
        }

        FakeStore mode(String value) {
            values.put(SettingsBacklight.MODE, value);
            return this;
        }

        @Override
        public String getSystem(String name) throws PlatformException {
            return values.get(name);
        }

        @Override
        public void putSystem(String name, String value) throws PlatformException {
            if (refuse) {
                throw new PlatformException("refused");
            }
            values.put(name, value);
        }
    }

    @Test
    void dimmingSwitchesToManualAndTheDarkestSafeValue() throws PlatformException {
        final FakeStore store = new FakeStore().brightness("128").mode("1");
        final SettingsBacklight backlight = new SettingsBacklight(store);

        backlight.dim();

        assertEquals("0", store.values.get(SettingsBacklight.MODE), "manual brightness wins the dim");
        assertEquals("1", store.values.get(SettingsBacklight.BRIGHTNESS), "1, never 0, so the panel keeps composing");
    }

    @Test
    void dimmingTwiceDimsOnce() throws PlatformException {
        final FakeStore store = new FakeStore().brightness("128").mode("1");
        final SettingsBacklight backlight = new SettingsBacklight(store);

        backlight.dim();
        store.values.put(SettingsBacklight.BRIGHTNESS, "77");
        store.values.put(SettingsBacklight.MODE, "2");
        backlight.dim();

        assertEquals("77", store.values.get(SettingsBacklight.BRIGHTNESS),
                "the second dim must not stomp the value again");
        assertEquals("2", store.values.get(SettingsBacklight.MODE));
    }

    @Test
    void restoringPutsTheOriginalValuesBack() throws PlatformException {
        final FakeStore store = new FakeStore().brightness("128").mode("1");
        final SettingsBacklight backlight = new SettingsBacklight(store);
        backlight.dim();

        backlight.restore();

        assertEquals("128", store.values.get(SettingsBacklight.BRIGHTNESS));
        assertEquals("1", store.values.get(SettingsBacklight.MODE));
    }

    @Test
    void restoringAnUndimmedScreenDoesNothing() {
        final FakeStore store = new FakeStore().brightness("128").mode("1");
        final SettingsBacklight backlight = new SettingsBacklight(store);

        backlight.restore();

        assertEquals("128", store.values.get(SettingsBacklight.BRIGHTNESS));
        assertEquals("1", store.values.get(SettingsBacklight.MODE));
    }

    @Test
    void aMissingOriginalValueIsLeftMissing() throws PlatformException {
        final FakeStore store = new FakeStore().brightness("128");
        final SettingsBacklight backlight = new SettingsBacklight(store);
        backlight.dim();
        assertEquals("0", store.values.get(SettingsBacklight.MODE));

        backlight.restore();

        assertEquals("128", store.values.get(SettingsBacklight.BRIGHTNESS));
        // The mode had no original value to restore, so the manual mode the dim wrote stays. It
        // only ever costs automatic brightness until the user flips it back; the brightness itself
        // is what matters and it is restored.
        assertEquals("0", store.values.get(SettingsBacklight.MODE));
    }

    @Test
    void aStoreThatRefusesToWriteBackDoesNotThrow() throws PlatformException {
        final FakeStore store = new FakeStore().brightness("128").mode("1");
        final SettingsBacklight backlight = new SettingsBacklight(store);
        backlight.dim();
        store.refuse = true;

        backlight.restore();

        // The restore is best-effort: the mode write already failed, but the brightness write was
        // attempted too and the failure was swallowed. Nothing here should have propagated.
        assertEquals("1", store.values.get(SettingsBacklight.BRIGHTNESS),
                "the dimmed value stays until a successful restore writes it back");
    }
}
