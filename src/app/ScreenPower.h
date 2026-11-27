#pragma once

#include "Settings.h"

namespace gs::app::screen {

// A time window rather than a single-shot timer: nothing fires, so nothing has to be cancelled
// when the window closes or the session ends.
inline constexpr int kToggleCooldownMs = 600;

// The first time a session reaches streaming, and only if the user asked for it and has not
// touched the screen state yet. Coming back from a reconnect is not a first time.
[[nodiscard]] bool autoOffWanted(bool streaming, bool wasStreaming, bool wasReconnecting, bool done,
                                 bool enabled) noexcept;

// Whether a double-tap at this place, with these modifiers, should switch the phone's display.
// `cooling` is true inside kToggleCooldownMs of the previous switch, whichever way it went.
[[nodiscard]] bool doubleTapToggles(settings::ScreenToggle mode, bool onContent, bool ctrlHeld,
                                    bool cooling) noexcept;

}
