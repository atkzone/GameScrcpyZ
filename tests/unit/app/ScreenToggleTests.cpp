#include "ScreenPower.h"

#include <doctest/doctest.h>

#include <array>

using namespace gs::app;
using settings::ScreenToggle;

TEST_CASE("a double-tap switches only where its mode allows")
{
    // mode, on the picture, Ctrl held, expected
    struct Case {
        ScreenToggle mode;
        bool onContent;
        bool ctrl;
        bool wanted;
    };
    constexpr std::array cases{
        Case{ScreenToggle::Frame, true, false, true},
        Case{ScreenToggle::Frame, true, true, true},
        Case{ScreenToggle::Frame, false, false, false},
        Case{ScreenToggle::Frame, false, true, false},
        Case{ScreenToggle::Letterbox, true, false, false},
        Case{ScreenToggle::Letterbox, true, true, false},
        Case{ScreenToggle::Letterbox, false, false, true},
        Case{ScreenToggle::Letterbox, false, true, true},
        Case{ScreenToggle::Ctrl, true, false, false},
        Case{ScreenToggle::Ctrl, true, true, true},
        Case{ScreenToggle::Ctrl, false, false, false},
        Case{ScreenToggle::Ctrl, false, true, true},
        Case{ScreenToggle::Off, true, false, false},
        Case{ScreenToggle::Off, true, true, false},
        Case{ScreenToggle::Off, false, false, false},
        Case{ScreenToggle::Off, false, true, false},
    };
    for (const Case& one : cases) {
        CAPTURE(static_cast<int>(one.mode));
        CAPTURE(one.onContent);
        CAPTURE(one.ctrl);
        CHECK(screen::doubleTapToggles(one.mode, one.onContent, one.ctrl, false) == one.wanted);
    }
}

TEST_CASE("the cooldown blocks every mode, whichever way the last switch went")
{
    constexpr std::array modes{ScreenToggle::Frame, ScreenToggle::Letterbox, ScreenToggle::Ctrl};
    for (const ScreenToggle mode : modes) {
        CAPTURE(static_cast<int>(mode));
        for (const bool onContent : {false, true}) {
            for (const bool ctrl : {false, true}) {
                CHECK_FALSE(screen::doubleTapToggles(mode, onContent, ctrl, true));
            }
        }
    }
    CHECK(screen::doubleTapToggles(ScreenToggle::Frame, true, false, false));
    CHECK(screen::kToggleCooldownMs > 0);
}
