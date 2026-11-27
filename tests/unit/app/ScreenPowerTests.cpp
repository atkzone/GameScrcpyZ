#include "ScreenPower.h"

#include <doctest/doctest.h>

using namespace gs::app;

TEST_CASE("the screen goes off once, the first time a session starts streaming")
{
    // streaming, was streaming, was reconnecting, done, enabled
    CHECK(screen::autoOffWanted(true, false, false, false, true));
    CHECK_FALSE(screen::autoOffWanted(true, true, false, false, true));
    CHECK_FALSE(screen::autoOffWanted(true, false, true, false, true));
    CHECK_FALSE(screen::autoOffWanted(true, false, false, true, true));
    CHECK_FALSE(screen::autoOffWanted(true, false, false, false, false));
    CHECK_FALSE(screen::autoOffWanted(false, false, false, false, true));
}

TEST_CASE("coming back from a reconnect is not a fresh start")
{
    for (const bool done : {false, true}) {
        CAPTURE(done);
        CHECK_FALSE(screen::autoOffWanted(true, false, true, done, true));
        CHECK_FALSE(screen::autoOffWanted(true, true, true, done, true));
    }
}

TEST_CASE("a session that ends before streaming never asks for it")
{
    for (const bool wasStreaming : {false, true}) {
        CAPTURE(wasStreaming);
        CHECK_FALSE(screen::autoOffWanted(false, wasStreaming, false, false, true));
    }
}
